#include "render/gpu.h"

#include <fstream>
#include <vector>

namespace omw {

bool GpuContext::init(const char* title, int width, int height, const std::filesystem::path& dir, std::string* error, [[maybe_unused]] void* window_scene) {
	shader_dir = dir;
	if (!SDL_Init(SDL_INIT_VIDEO)) {
		if (error) *error = SDL_GetError();
		return false;
	}
	const SDL_GPUShaderFormat wanted = SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB;
	device = SDL_CreateGPUDevice(wanted, false, nullptr);
	if (!device) {
		if (error) *error = SDL_GetError();
		return false;
	}
	const SDL_GPUShaderFormat have = SDL_GetGPUShaderFormats(device);
	if (have & SDL_GPU_SHADERFORMAT_SPIRV) { format = SDL_GPU_SHADERFORMAT_SPIRV; format_ext = ".spv"; }
	else if (have & SDL_GPU_SHADERFORMAT_DXIL) { format = SDL_GPU_SHADERFORMAT_DXIL; format_ext = ".dxil"; }
	// Metal: precompiled libraries are preferred (built by CMake on Apple hosts); the MSL source is compiled by the driver at load.
	else if (have & SDL_GPU_SHADERFORMAT_METALLIB) { format = SDL_GPU_SHADERFORMAT_METALLIB; format_ext = ".metallib"; }
	else if (have & SDL_GPU_SHADERFORMAT_MSL) { format = SDL_GPU_SHADERFORMAT_MSL; format_ext = ".msl"; }
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
	SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
#endif
	SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE;
#ifdef SDL_PLATFORM_MACOS
	flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
#endif
#if defined(SDL_PLATFORM_IOS)
	if (window_scene) {
		const SDL_PropertiesID props = SDL_CreateProperties();
		if (props) {
			if (SDL_SetPointerProperty(props, SDL_PROP_WINDOW_CREATE_WINDOWSCENE_POINTER, window_scene) &&
				SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title) &&
				SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, width) &&
				SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, height) &&
				SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true))
				window = SDL_CreateWindowWithProperties(props);
			SDL_DestroyProperties(props);
		}
	} else
#endif
	{
		window = SDL_CreateWindow(title, width, height, flags);
	}
	if (!window || !SDL_ClaimWindowForGPUDevice(device, window)) {
		if (error) *error = SDL_GetError();
		return false;
	}
	// Premultiplication-free SDR output; vsync keeps the 60 Hz pacing of the original.
	SDL_SetGPUSwapchainParameters(device, window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC);
	// Started by a launcher, the new window would otherwise open behind it without keyboard focus.
	SDL_RaiseWindow(window);
	return true;
}

void GpuContext::shutdown() {
	SDL_free(metallib);
	metallib = nullptr;
	metallib_size = 0;
	if (device && window) SDL_ReleaseWindowFromGPUDevice(device, window);
	if (window) SDL_DestroyWindow(window);
	if (device) SDL_DestroyGPUDevice(device);
	window = nullptr;
	device = nullptr;
	SDL_Quit();
}

SDL_GPUShader* GpuContext::load_shader(const std::string& name, SDL_GPUShaderStage stage, Uint32 samplers, Uint32 uniform_buffers) {
	// SDL_LoadFile also reads Android assets (the shaders ship inside the APK) and iOS/macOS bundle paths.
	size_t code_size = 0;
	void* code = nullptr;
	std::string entry = "main";
	if (format == SDL_GPU_SHADERFORMAT_METALLIB) {
		// All shaders live in one library; each entry point is called omw_<name with '.' as '_'> (cmake/CompileMetal.cmake).
		if (!metallib) {
			const auto lib = (shader_dir / "shaders.metallib").u8string();
			metallib = SDL_LoadFile(std::string(lib.begin(), lib.end()).c_str(), &metallib_size);
			if (!metallib) return nullptr;
		}
		code = metallib;
		code_size = metallib_size;
		entry = "omw_" + name;
		for (char& c : entry)
			if (c == '.') c = '_';
	} else {
		const auto u8 = (shader_dir / (name + format_ext)).u8string(); // SDL takes UTF-8 paths
		code = SDL_LoadFile(std::string(u8.begin(), u8.end()).c_str(), &code_size);
		if (!code) return nullptr;
		if (format == SDL_GPU_SHADERFORMAT_MSL) entry = "main0";
	}
	SDL_GPUShaderCreateInfo info{};
	info.code = static_cast<const Uint8*>(code);
	info.code_size = code_size;
	info.entrypoint = entry.c_str();
	info.format = format;
	info.stage = stage;
	info.num_samplers = samplers;
	info.num_uniform_buffers = uniform_buffers;
	SDL_GPUShader* shader = SDL_CreateGPUShader(device, &info);
	if (code != metallib) SDL_free(code);
	return shader;
}

SDL_GPUTexture* GpuContext::create_texture_rgba8(int w, int h, const void* pixels, bool render_target) {
	SDL_GPUTextureCreateInfo ti{};
	ti.type = SDL_GPU_TEXTURETYPE_2D;
	ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
	ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | (render_target ? SDL_GPU_TEXTUREUSAGE_COLOR_TARGET : 0);
	ti.width = static_cast<Uint32>(w);
	ti.height = static_cast<Uint32>(h);
	ti.layer_count_or_depth = 1;
	ti.num_levels = 1;
	SDL_GPUTexture* tex = SDL_CreateGPUTexture(device, &ti);
	if (tex && pixels && !upload_texture_rgba8(tex, w, h, pixels)) {
		SDL_ReleaseGPUTexture(device, tex);
		return nullptr;
	}
	return tex;
}

bool GpuContext::upload_texture_rgba8(SDL_GPUTexture* tex, int w, int h, const void* pixels) {
	if (w <= 0 || h <= 0 || static_cast<uint64_t>(w) * h > UINT32_MAX / 4) return false;
	const Uint32 bytes = static_cast<Uint32>(w) * h * 4;
	SDL_GPUTransferBufferCreateInfo tb{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes, 0};
	SDL_GPUTransferBuffer* tbuf = SDL_CreateGPUTransferBuffer(device, &tb);
	if (!tbuf) return false;
	void* map = SDL_MapGPUTransferBuffer(device, tbuf, false);
	if (!map) {
		SDL_ReleaseGPUTransferBuffer(device, tbuf);
		return false;
	}
	SDL_memcpy(map, pixels, bytes);
	SDL_UnmapGPUTransferBuffer(device, tbuf);
	SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
	if (!cmd) {
		SDL_ReleaseGPUTransferBuffer(device, tbuf);
		return false;
	}
	SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cmd);
	SDL_GPUTextureTransferInfo src{tbuf, 0, 0, 0};
	SDL_GPUTextureRegion dst{};
	dst.texture = tex;
	dst.w = static_cast<Uint32>(w);
	dst.h = static_cast<Uint32>(h);
	dst.d = 1;
	SDL_UploadToGPUTexture(cp, &src, &dst, true);
	SDL_EndGPUCopyPass(cp);
	const bool submitted = SDL_SubmitGPUCommandBuffer(cmd);
	SDL_ReleaseGPUTransferBuffer(device, tbuf);
	return submitted;
}

} // namespace omw
