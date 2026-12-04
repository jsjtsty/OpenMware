#pragma once

#include <memory>

namespace omw::ffmpeg {

template<class T, void (*Free)(T**)>
struct Deleter {
	void operator()(T* ptr) const { Free(&ptr); }
};

template<class T, void (*Free)(T**)>
using Ptr = std::unique_ptr<T, Deleter<T, Free>>;

} // namespace omw::ffmpeg
