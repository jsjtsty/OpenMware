#include "render/text_raster.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_ADVANCES_H
#include FT_TRUETYPE_TABLES_H

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>

namespace omw {

struct FontLibrary::Backend {
	FT_Library library = nullptr;

	Backend() { FT_Init_FreeType(&library); }
	~Backend() { if (library) FT_Done_FreeType(library); }
};

struct FontFace {
	std::vector<uint8_t> data; // FreeType reads the font in place for the lifetime of the face.
	FT_Face face = nullptr;
	int ascent = 0, descent = 0;
	FT_F26Dot6 raster_size = 0;

	~FontFace() { if (face) FT_Done_Face(face); }

	bool open(FT_Library library) {
		if (!library || data.empty() || data.size() > static_cast<size_t>(std::numeric_limits<FT_Long>::max()) ||
			FT_New_Memory_Face(library, data.data(), static_cast<FT_Long>(data.size()), 0, &face)) return false;

		// Use hhea for baseline metrics and keep the script's size in pixels per em.
		const auto* hhea = static_cast<const TT_HoriHeader*>(FT_Get_Sfnt_Table(face, FT_SFNT_HHEA));
		ascent = hhea ? hhea->Ascender : face->ascender;
		descent = hhea ? hhea->Descender : face->descender;
		if (FT_IS_SCALABLE(face) && face->units_per_EM > 0 && ascent > descent && !FT_Select_Charmap(face, FT_ENCODING_UNICODE))
			return true;

		FT_Done_Face(face);
		face = nullptr;
		return false;
	}

	float units_to_pixels(float height) const { return height / static_cast<float>(face->units_per_EM); }
};

namespace {

// The font files shipped in font.npk.
const char* const kFontFiles[] = {"media/font/notosanssc-light.otf", "media/font/notoserifsc-regular.otf"};

// Games of the older engine generation ship no CJK font (they used the system's): these files of the host are tried instead.
const char* const kSystemFontFiles[] = {
	"/System/Library/Fonts/Hiragino Sans GB.ttc",
	"/System/Library/Fonts/STHeiti Medium.ttc",
	"/System/Library/Fonts/STHeiti Light.ttc",
	"C:/Windows/Fonts/msyh.ttc",
	"C:/Windows/Fonts/simhei.ttf",
	"C:/Windows/Fonts/msgothic.ttc",
	"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
	"/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
	"/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
	"/system/fonts/NotoSansCJK-Regular.ttc",
};

bool read_disk_file(const char* path, std::vector<uint8_t>& out) {
	std::ifstream in(path, std::ios::binary);
	if (!in) return false;
	out.assign(std::istreambuf_iterator<char>(in), {});
	return !out.empty();
}

std::string normalize(const std::string& s) {
	std::string r;
	for (char c : s) {
		if (std::isalnum(static_cast<unsigned char>(c))) r += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return r;
}

std::string file_key(const std::string& path) {
	const size_t slash = path.find_last_of('/');
	std::string base = path.substr(slash == std::string::npos ? 0 : slash + 1);
	const size_t dot = base.find_last_of('.');
	if (dot != std::string::npos) base.resize(dot);
	return normalize(base);
}

std::vector<uint32_t> decode_utf8(const std::string& s) {
	std::vector<uint32_t> out;
	for (size_t i = 0; i < s.size();) {
		const unsigned char c = static_cast<unsigned char>(s[i]);
		uint32_t cp = c;
		int n = 0;
		if (c >= 0xF0) { cp = c & 0x07; n = 3; }
		else if (c >= 0xE0) { cp = c & 0x0F; n = 2; }
		else if (c >= 0xC0) { cp = c & 0x1F; n = 1; }
		i++;
		for (; n > 0 && i < s.size(); n--, i++) cp = (cp << 6) | (static_cast<unsigned char>(s[i]) & 0x3F);
		out.push_back(cp);
	}
	return out;
}

bool is_half_width(uint32_t cp) { return cp < 0x80 || (cp >= 0xFF61 && cp <= 0xFF9F); }

// Characters that must not begin a line (closing brackets, punctuation, small kana, long vowel mark).
bool no_line_start(uint32_t cp) {
	static const uint32_t set[] = {U'、', U'。', U'，', U'．', U'）', U'」', U'』', U'】', U'〉', U'》', U'〕', U'！', U'？', U'ー',
								   U'…', U'・', U'：', U'；', U'”', U'’', U')', U']', U'}', U',', U'.', U'!', U'?', U'ぁ', U'ぃ',
								   U'ぅ', U'ぇ', U'ぉ', U'っ', U'ゃ', U'ゅ', U'ょ', U'ァ', U'ィ', U'ゥ', U'ェ', U'ォ', U'ッ', U'ャ', U'ュ', U'ョ'};
	return std::find(std::begin(set), std::end(set), cp) != std::end(set);
}

float advance_of(const FontEntry& f, uint32_t cp) {
	if (!f.face || !f.face->face) return f.size;
	FT_Fixed advance = 0;
	const FT_Face face = f.face->face;
	if (FT_Get_Advance(face, FT_Get_Char_Index(face, cp), FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING, &advance)) return f.size;
	return static_cast<float>(advance) * f.face->units_to_pixels(f.size);
}

float descent_of(const FontEntry& f) { // distance from the baseline to the lowest glyph edge
	return f.face && f.face->face ? -f.face->descent * f.face->units_to_pixels(f.size) : f.size * 0.12f;
}

float ascent_of(const FontEntry& f) {
	return f.face && f.face->face ? f.face->ascent * f.face->units_to_pixels(f.size) : f.size * 0.88f;
}

} // namespace

FontLibrary::FontLibrary() : backend_(std::make_unique<Backend>()) {}
FontLibrary::~FontLibrary() = default;

void FontLibrary::register_font(const std::string& name, const std::string& family, float size) { fonts_[name] = {family, size}; }

FontFace* FontLibrary::face_for_family(const std::string& family) {
	const std::string want = normalize(family);
	std::string best_path;
	for (const char* path : kFontFiles) {
		const std::string key = file_key(path);
		if (!want.empty() && (key.rfind(want, 0) == 0 || want.rfind(key, 0) == 0)) {
			best_path = path;
			break;
		}
	}
	// Families the game asks for but does not ship (e.g. "Droid Serif" for subtitles): pick the bundled face of the same style.
	if (best_path.empty() && want.find("serif") != std::string::npos && want.find("sans") == std::string::npos) best_path = kFontFiles[1];
	if (best_path.empty()) best_path = kFontFiles[0];
	auto it = faces_.find(best_path);
	if (it != faces_.end()) return it->second.get();
	auto face = std::make_unique<FontFace>();
	const auto load_disk_face = [&](const char* path) {
		return read_disk_file(path, face->data) && face->open(backend_->library);
	};
	bool loaded = files_ && files_->read(best_path, face->data) && face->open(backend_->library);
	if (!loaded) {
		if (const char* env = std::getenv("OMW_FONT")) loaded = load_disk_face(env);
		for (const char* path : kSystemFontFiles) {
			if (loaded) break;
			loaded = load_disk_face(path);
		}
	}
	FontFace* raw = face.get();
	faces_[best_path] = std::move(face);
	return raw;
}

FontEntry FontLibrary::lookup(const std::string& name) {
	FontEntry e;
	auto it = fonts_.find(name);
	if (it != fonts_.end()) {
		e.face = face_for_family(it->second.first);
		e.size = it->second.second;
	} else {
		e.face = face_for_family(name);
		e.size = 21.f;
	}
	return e;
}

TextLayout layout_text(const std::vector<TextRun>& runs, const TextStyle& st) {
	TextLayout out;
	const float size = st.font.size;
	const float ruby_h = st.ruby_font.size;
	bool has_ruby = false; // the room above a line is only reserved when the text carries ruby
	for (const TextRun& r : runs) has_ruby = has_ruby || !r.ruby.empty();
	const float base_dy = has_ruby ? std::max(0.f, ruby_h + st.ruby_offset) : 0.f; // top of the base glyph box inside a line
	const float pitch = base_dy + size + st.row_space;
	const float limit = st.field_w > 0 ? static_cast<float>(st.field_w) : 1e9f;
	const float asc = ascent_of(st.font), desc = descent_of(st.font), ruby_asc = ascent_of(st.ruby_font);

	float x = 0, line_top = 0;
	bool line_empty = true;
	int ruby_index = 0;
	int line_no = 0;
	bool any_center = false;
	std::vector<int> glyph_line, base_line, ruby_line; // line of each glyph / base character / ruby block (for <center>)
	std::vector<char> glyph_center;
	std::vector<char> base_center, ruby_center;
	auto newline = [&]() {
		x = 0;
		line_top += pitch;
		line_empty = true;
		line_no++;
	};

	for (const TextRun& run : runs) {
		const std::vector<uint32_t> cps = decode_utf8(run.text);
		const int first_base = out.char_count;
		float run_x0 = x, run_line_top = line_top;
		int run_line_no = line_no;
		bool run_started = false;
		any_center = any_center || run.center;
		for (uint32_t cp : cps) {
			if (cp == '\r' || cp == '\t') continue;
			if (cp == '\n') {
				newline();
				continue;
			}
			float adv = is_half_width(cp) ? advance_of(st.font, cp) + st.pitch_half : size + st.pitch_full;
			if (!line_empty && x + adv > limit && !no_line_start(cp)) newline();
			if (!run_started) {
				run_x0 = x;
				run_line_top = line_top;
				run_line_no = line_no;
				run_started = true;
			}
			LaidGlyph g;
			g.cp = cp;
			g.x = x;
			g.baseline = line_top + base_dy + asc;
			g.size = size;
			g.face = st.font.face;
			g.index = out.char_count++;
			out.glyphs.push_back(g);
			glyph_line.push_back(line_no);
			glyph_center.push_back(run.center);
			out.char_rects.push_back({x, line_top + base_dy, adv, size});
			base_line.push_back(line_no);
			base_center.push_back(run.center);
			x += adv;
			out.width = std::max(out.width, x); // the widest line, not just the last one
			line_empty = false;
		}
		if (!run.ruby.empty() && run_started) {
			const std::vector<uint32_t> rc = decode_utf8(run.ruby);
			float rw = 0;
			for (uint32_t cp : rc) rw += advance_of(st.ruby_font, cp);
			const float base_w = x - run_x0;
			float rx = run_x0 + (base_w - rw) * 0.5f;
			const float start = rx;
			for (uint32_t cp : rc) {
				LaidGlyph g;
				g.cp = cp;
				g.x = rx;
				g.baseline = run_line_top + ruby_asc;
				g.size = ruby_h;
				g.face = st.ruby_font.face;
				g.index = ruby_index;
				g.ruby = true;
				g.base_first = first_base;
				out.glyphs.push_back(g);
				glyph_line.push_back(run_line_no);
				glyph_center.push_back(run.center);
				rx += advance_of(st.ruby_font, cp);
			}
			out.ruby_rects.push_back({start, run_line_top, rw, ruby_h});
			ruby_line.push_back(run_line_no);
			ruby_center.push_back(run.center);
			ruby_index++;
		}
	}
	out.height = line_top + (line_empty ? 0.f : std::max(pitch, base_dy + asc + desc)); // negative row spacing must not clip the glyphs
	if (!out.glyphs.empty()) { // text that ends with a line break must still keep the descent of its last glyph row
		float bottom = 0;
		for (const LaidGlyph& g : out.glyphs)
			if (!g.ruby) bottom = std::max(bottom, g.baseline + desc);
		out.height = std::max(out.height, bottom);
	}

	if (any_center) {
		// <center>: each such line is centered in the text field (the screen width when the script gave none).
		const float field = st.field_w > 0 ? static_cast<float>(st.field_w) : 1024.f;
		std::vector<float> line_right(static_cast<size_t>(line_no) + 1, 0.f);
		for (size_t i = 0; i < out.char_rects.size(); i++)
			line_right[base_line[i]] = std::max(line_right[base_line[i]], out.char_rects[i].x + out.char_rects[i].w);
		auto shift = [&](int line) { return std::max(0.f, (field - line_right[line]) * 0.5f); };
		for (size_t i = 0; i < out.glyphs.size(); i++)
			if (glyph_center[i]) out.glyphs[i].x += shift(glyph_line[i]);
		for (size_t i = 0; i < out.char_rects.size(); i++)
			if (base_center[i]) out.char_rects[i].x += shift(base_line[i]);
		for (size_t i = 0; i < out.ruby_rects.size(); i++)
			if (ruby_center[i]) out.ruby_rects[i].x += shift(ruby_line[i]);
		out.width = std::max(out.width, field);
	}
	return out;
}

namespace {

void over(uint8_t* px, const float rgb[3], float a) {
	if (a <= 0.f) return;
	const float da = px[3] / 255.f;
	const float oa = a + da * (1.f - a);
	for (int c = 0; c < 3; c++) {
		const float dc = px[c] / 255.f;
		const float oc = oa > 0.f ? (rgb[c] * a + dc * da * (1.f - a)) / oa : 0.f;
		px[c] = static_cast<uint8_t>(std::clamp(oc, 0.f, 1.f) * 255.f + 0.5f);
	}
	px[3] = static_cast<uint8_t>(std::clamp(oa, 0.f, 1.f) * 255.f + 0.5f);
}

FT_GlyphSlot rasterized_glyph(const LaidGlyph& g, float scale) {
	if (!g.face || !g.face->face) return nullptr;
	auto& font = *g.face;
	const double em_size = static_cast<double>(g.size) * scale;
	if (!std::isfinite(em_size) || em_size <= 0.0 || em_size > 65535.0) return nullptr;
	const auto size = static_cast<FT_F26Dot6>(std::max(1L, std::lround(em_size * 64.0)));
	if (size != font.raster_size) {
		if (FT_Set_Char_Size(font.face, 0, size, 72, 72)) return nullptr;
		font.raster_size = size;
	}
	// Unhinted grayscale outlines keep the same logical layout at every supersampling factor.
	if (FT_Load_Char(font.face, g.cp, FT_LOAD_RENDER | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) return nullptr;
	auto* glyph = font.face->glyph;
	return glyph->bitmap.pixel_mode == FT_PIXEL_MODE_GRAY && glyph->bitmap.buffer ? glyph : nullptr;
}

void draw_glyph(const LaidGlyph& g, FT_GlyphSlot glyph, float ox, float oy, const float rgb[3], float alpha,
				int w, int h, float k, uint8_t* rgba) {
	const FT_Bitmap& bitmap = glyph->bitmap;
	const int gw = static_cast<int>(bitmap.width), gh = static_cast<int>(bitmap.rows);
	const int px0 = static_cast<int>(std::floor((g.x + ox) * k)) + glyph->bitmap_left;
	const int py0 = static_cast<int>(std::floor((g.baseline + oy) * k)) - glyph->bitmap_top;
	const float opacity = alpha / std::max(1, bitmap.num_grays - 1);
	const auto* first_row = bitmap.pitch < 0 ? bitmap.buffer - static_cast<std::ptrdiff_t>(bitmap.pitch) * (gh - 1)
											  : bitmap.buffer;
	for (int y = 0; y < gh; y++) {
		const int py = py0 + y;
		if (py < 0 || py >= h) continue;
		const auto* row = first_row + static_cast<std::ptrdiff_t>(bitmap.pitch) * y;
		for (int x = 0; x < gw; x++) {
			const int px = px0 + x;
			if (px < 0 || px >= w) continue;
			over(&rgba[(static_cast<size_t>(py) * w + px) * 4], rgb, row[x] * opacity);
		}
	}
}

} // namespace

const uint8_t* TextRaster::draw(const TextLayout& layout, const TextStyle& st, int visible, int w, int h, float k) {
	const size_t bytes = static_cast<size_t>(w) * h * 4;
	if (bytes > capacity_) {
		pixels_ = std::make_unique_for_overwrite<uint8_t[]>(bytes);
		capacity_ = bytes;
	}
	auto* rgba = pixels_.get();
	std::memset(rgba, 0, bytes);
	auto shown = [&](const LaidGlyph& g) { return g.ruby ? g.base_first < visible : g.index < visible; };
	if (st.shadow_type != 0 && st.shadow_gap > 0) {
		const float gap = static_cast<float>(st.shadow_gap);
		static const float dirs[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {0.7f, 0.7f}, {-0.7f, 0.7f}, {0.7f, -0.7f}, {-0.7f, -0.7f}};
		for (const LaidGlyph& g : layout.glyphs) {
			if (!shown(g)) continue;
			const auto glyph = rasterized_glyph(g, k);
			if (!glyph) continue;
			for (const auto& d : dirs)
				draw_glyph(g, glyph, d[0] * gap, d[1] * gap, st.shadow_color, st.shadow_power * 0.5f, w, h, k, rgba);
		}
	}
	for (const LaidGlyph& g : layout.glyphs) {
		if (!shown(g)) continue;
		const auto glyph = rasterized_glyph(g, k);
		if (!glyph) continue;
		const auto it = g.ruby ? st.char_color.end() : st.char_color.find(g.index);
		draw_glyph(g, glyph, 0, 0, it != st.char_color.end() ? it->second.data() : st.color, 1.f, w, h, k, rgba);
	}
	return rgba;
}

} // namespace omw
