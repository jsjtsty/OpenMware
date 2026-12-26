// Natives that only the older games of the engine (The Song of Saya) use: SQIniFileReader and friends.
#include "game/game_files.h"
#include "script/bind.h"
#include "script/host.h"
#include "util/utf8_path.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <vector>

namespace omw {
namespace {

using sqb::arg_int;
using sqb::arg_path;
using sqb::arg_string;

std::string lower(std::string s) {
	for (char& c : s)
		if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
	return s;
}

std::string trim(const std::string& s) {
	size_t b = 0, e = s.size();
	while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) b++;
	while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) e--;
	return s.substr(b, e - b);
}

// An .ini file: "[section]" headers, "key=value" lines, '#' starts a comment (also after a value, unless the value is in double quotes). Names are case-insensitive.
struct IniFile {
	std::map<std::string, std::string> values; // "section\nkey" -> value

	bool parse(const std::vector<uint8_t>& data) {
		values.clear();
		size_t pos = (data.size() >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) ? 3 : 0;
		std::string section;
		while (pos < data.size()) {
			size_t end = pos;
			while (end < data.size() && data[end] != '\n') end++;
			std::string line(reinterpret_cast<const char*>(data.data()) + pos, end - pos);
			pos = end + 1;
			line = trim(line);
			if (line.empty() || line.front() == '#') continue;
			if (line.front() == '[') {
				const auto close = line.find(']');
				section = lower(trim(line.substr(1, close == std::string::npos ? std::string::npos : close - 1)));
				continue;
			}
			const auto eq = line.find('=');
			if (eq == std::string::npos) continue;
			std::string value = trim(line.substr(eq + 1));
			if (!value.empty() && value.front() == '"') { // quoted: may contain '#'
				const auto close = value.find('"', 1);
				value = value.substr(1, close == std::string::npos ? std::string::npos : close - 1);
			} else if (const auto hash = value.find('#'); hash != std::string::npos) {
				value = trim(value.substr(0, hash));
			}
			values[section + "\n" + lower(trim(line.substr(0, eq)))] = value;
		}
		return true;
	}
	const std::string* find(const std::string& section, const std::string& key) const {
		const auto it = values.find(lower(section) + "\n" + lower(key));
		return it == values.end() ? nullptr : &it->second;
	}
};

#define INI sqb::self<IniFile>(v)

SQInteger ini_ctor(HSQUIRRELVM v) {
	sqb::attach<IniFile>(v);
	return 0;
}

SQInteger ini_load(HSQUIRRELVM v) { // (file) -> 0 on success, like the other natives
	const std::string name = arg_string(v, 2);
	std::vector<uint8_t> data;
	bool ok = false;
	if (const GameFiles* gf = ScriptHost::current()->files; gf && gf->read(name, data)) ok = true;
	if (!ok) {
		std::ifstream in(path_from_utf8(name), std::ios::binary);
		if (in) {
			data.assign(std::istreambuf_iterator<char>(in), {});
			ok = true;
		}
	}
	if (ok) INI->parse(data);
	sq_pushinteger(v, ok ? 0 : -1);
	return 1;
}

SQInteger ini_get_string(HSQUIRRELVM v) { // (section, key, default)
	const std::string* s = INI->find(arg_string(v, 2), arg_string(v, 3));
	sq_pushstring(v, s ? s->c_str() : arg_string(v, 4).c_str(), -1);
	return 1;
}

SQInteger ini_get_int(HSQUIRRELVM v) { // (section, key, default)
	const std::string* s = INI->find(arg_string(v, 2), arg_string(v, 3));
	if (s && !s->empty()) {
		char* end = nullptr;
		const long n = std::strtol(s->c_str(), &end, 0);
		if (end != s->c_str()) {
			sq_pushinteger(v, static_cast<SQInteger>(n));
			return 1;
		}
	}
	sq_pushinteger(v, arg_int(v, 4));
	return 1;
}

// --- SQN1ScriptReader: the text scripts (.nps) of the visual novel layer ------------------------------------------------
// A script is HTML-like text. Each source line becomes a list of elements: text runs ({name = "", value = text}) and tags
// ({name = "TAG" (upper case; "/TAG" for a closing one), attr = {KEY = value}}). "//" starts a comment, "<! ...>" is a comment tag.
struct ScriptElement {
	std::string name;
	std::string value;
	std::vector<std::pair<std::string, std::string>> attr;
};

std::string upper(std::string s) {
	for (char& c : s)
		if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
	return s;
}

struct N1Script {
	std::vector<std::vector<ScriptElement>> lines;

	static std::vector<ScriptElement> parse_line(const std::string& text) {
		std::vector<ScriptElement> out;
		std::string run;
		auto flush = [&] {
			if (!run.empty()) out.push_back({"", run, {}});
			run.clear();
		};
		size_t i = 0;
		while (i < text.size()) {
			if (text.compare(i, 2, "//") == 0) break;
			if (text[i] != '<') {
				run += text[i++];
				continue;
			}
			size_t j = i + 1;
			if (j < text.size() && text[j] == '!') { // <! comment>
				const auto close = text.find('>', j);
				i = close == std::string::npos ? text.size() : close + 1;
				continue;
			}
			flush();
			ScriptElement e;
			if (j < text.size() && text[j] == '/') e.name = "/", j++;
			size_t k = j;
			while (k < text.size() && !std::isspace(static_cast<unsigned char>(text[k])) && text[k] != '>') k++;
			e.name += upper(text.substr(j, k - j));
			j = k;
			while (j < text.size() && text[j] != '>') {
				while (j < text.size() && std::isspace(static_cast<unsigned char>(text[j]))) j++;
				if (j >= text.size() || text[j] == '>') break;
				k = j;
				while (k < text.size() && !std::isspace(static_cast<unsigned char>(text[k])) && text[k] != '=' && text[k] != '>') k++;
				std::string key = upper(text.substr(j, k - j)), value;
				j = k;
				while (j < text.size() && std::isspace(static_cast<unsigned char>(text[j]))) j++;
				if (j < text.size() && text[j] == '=') {
					j++;
					while (j < text.size() && std::isspace(static_cast<unsigned char>(text[j]))) j++;
					if (j < text.size() && text[j] == '"') {
						const auto close = text.find('"', j + 1);
						value = text.substr(j + 1, close == std::string::npos ? std::string::npos : close - j - 1);
						j = close == std::string::npos ? text.size() : close + 1;
					} else {
						k = j;
						while (k < text.size() && !std::isspace(static_cast<unsigned char>(text[k])) && text[k] != '>') k++;
						value = text.substr(j, k - j);
						j = k;
					}
				}
				if (key.empty()) { j++; continue; }
				e.attr.emplace_back(std::move(key), std::move(value));
			}
			out.push_back(std::move(e));
			i = j < text.size() ? j + 1 : j;
		}
		flush();
		return out;
	}

	void parse(const std::vector<uint8_t>& data) {
		lines.clear();
		size_t pos = (data.size() >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) ? 3 : 0;
		while (pos < data.size()) {
			size_t end = pos;
			while (end < data.size() && data[end] != '\n') end++;
			size_t stop = end;
			if (stop > pos && data[stop - 1] == '\r') stop--;
			lines.push_back(parse_line(std::string(reinterpret_cast<const char*>(data.data()) + pos, stop - pos)));
			pos = end + 1;
		}
	}
};

#define N1 sqb::self<N1Script>(v)

SQInteger n1_ctor(HSQUIRRELVM v) {
	sqb::attach<N1Script>(v);
	return 0;
}

SQInteger n1_read(HSQUIRRELVM v) { // (path) -> 0 on success
	const std::string name = arg_string(v, 2);
	std::vector<uint8_t> data;
	bool ok = false;
	if (const GameFiles* gf = ScriptHost::current()->files; gf && (gf->read(name, data) || gf->read("media/script/nps/" + name, data))) ok = true;
	if (ok) N1->parse(data);
	sq_pushinteger(v, ok ? 0 : -1);
	return 1;
}

SQInteger n1_line_num(HSQUIRRELVM v) {
	sq_pushinteger(v, static_cast<SQInteger>(N1->lines.size()));
	return 1;
}

SQInteger n1_get_line(HSQUIRRELVM v) { // (index) -> array of {name, value, attr}, or null past the end
	const SQInteger index = arg_int(v, 2, -1);
	if (index < 0 || static_cast<size_t>(index) >= N1->lines.size()) {
		sq_pushnull(v);
		return 1;
	}
	const auto& line = N1->lines[static_cast<size_t>(index)];
	sq_newarray(v, 0);
	for (const ScriptElement& e : line) {
		sq_newtable(v);
		sq_pushstring(v, "name", -1);
		sq_pushstring(v, e.name.c_str(), -1);
		sq_newslot(v, -3, SQFalse);
		sq_pushstring(v, "value", -1);
		sq_pushstring(v, e.value.c_str(), -1);
		sq_newslot(v, -3, SQFalse);
		sq_pushstring(v, "attr", -1);
		sq_newtable(v);
		for (const auto& [key, value] : e.attr) {
			sq_pushstring(v, key.c_str(), -1);
			sq_pushstring(v, value.c_str(), -1);
			sq_newslot(v, -3, SQFalse);
		}
		sq_newslot(v, -3, SQFalse);
		sq_arrayappend(v, -2);
	}
	return 1;
}

// ConvertN1CalcString("a=1") -> [operator or null, left term, right term]. The operator is one of + - * / % = ! < >; a term is
// an integer (digits only), TRUE/FALSE as 1/0, otherwise the name of a variable; an empty term is null.
void push_calc_term(HSQUIRRELVM v, const std::string& term) {
	if (term.empty()) {
		sq_pushnull(v);
		return;
	}
	const bool digits = std::all_of(term.begin(), term.end(), [](char c) { return c >= '0' && c <= '9'; });
	if (digits) {
		sq_pushinteger(v, static_cast<SQInteger>(std::atoi(term.c_str())));
		return;
	}
	const std::string up = upper(term);
	if (up == "TRUE") sq_pushinteger(v, 1);
	else if (up == "FALSE") sq_pushinteger(v, 0);
	else sq_pushstring(v, term.c_str(), -1);
}

SQInteger convert_n1_calc_string(HSQUIRRELVM v) {
	const std::string text = arg_string(v, 2);
	const auto at = text.find_first_of("+-*/%=!<>");
	sq_newarray(v, 0);
	if (at == std::string::npos) {
		sq_pushnull(v);
		sq_arrayappend(v, -2);
		push_calc_term(v, text);
		sq_arrayappend(v, -2);
		sq_pushnull(v);
		sq_arrayappend(v, -2);
		return 1;
	}
	sq_pushstring(v, text.substr(at, 1).c_str(), -1);
	sq_arrayappend(v, -2);
	push_calc_term(v, text.substr(0, at));
	sq_arrayappend(v, -2);
	push_calc_term(v, text.substr(at + 1));
	sq_arrayappend(v, -2);
	return 1;
}

SQInteger check_file_exists(HSQUIRRELVM v) { // (path) -> bool: in the game archives, else on the disk
	const std::string name = arg_string(v, 2);
	const GameFiles* gf = ScriptHost::current()->files;
	std::error_code ec;
	sq_pushbool(v, (gf && gf->exists(name)) || std::filesystem::exists(arg_path(v, 2), ec) ? SQTrue : SQFalse);
	return 1;
}

} // namespace

void register_saya_classes(ScriptHost& h) {
	h.begin_class("SQIniFileReader");
	h.add_method("constructor", ini_ctor);
	h.add_method("load", ini_load);
	h.add_method("getString", ini_get_string);
	h.add_method("getInt", ini_get_int);
	h.end_class();

	h.begin_class("SQN1ScriptReader");
	h.add_method("constructor", n1_ctor);
	h.add_method("read", n1_read);
	h.add_method("getLineNum", n1_line_num);
	h.add_method("getLine", n1_get_line);
	h.end_class();

	h.add_global("ConvertN1CalcString", convert_n1_calc_string);
	h.add_global("CheckFileExists", check_file_exists);
}

} // namespace omw
