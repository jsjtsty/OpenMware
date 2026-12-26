#include <squirrel.h>
#include <cstdio>
#include <cstring>
#include <vector>

static_assert(sizeof(SQInteger) == 4 && sizeof(SQUnsignedInteger) == 4);
static_assert(sizeof(SQFloat) == 4);
static_assert(sizeof(SQRawObjectVal) == sizeof(void*) && sizeof(SQHash) == sizeof(void*));

struct Stream {
	std::vector<unsigned char> bytes;
	size_t pos = 0;
	static SQInteger write(void* ctx, void* data, SQInteger n) {
		auto& s = *static_cast<Stream*>(ctx);
		auto* p = static_cast<unsigned char*>(data);
		s.bytes.insert(s.bytes.end(), p, p + n);
		return n;
	}
	static SQInteger read(void* ctx, void* data, SQInteger n) {
		auto& s = *static_cast<Stream*>(ctx);
		if (n < 0 || size_t(n) > s.bytes.size() - s.pos) return -1;
		std::memcpy(data, s.bytes.data() + s.pos, n);
		s.pos += n;
		return n;
	}
};

static bool check(HSQUIRRELVM vm, const char* code, SQInteger expected) {
	sq_settop(vm, 0);
	Stream stream;
	if (SQ_FAILED(sq_compilebuffer(vm, code, SQInteger(std::strlen(code)), "test", SQTrue)) ||
	    SQ_FAILED(sq_writeclosure(vm, Stream::write, &stream))) return false;
	sq_pop(vm, 1);
	if (SQ_FAILED(sq_readclosure(vm, Stream::read, &stream)) || stream.pos != stream.bytes.size()) return false;
	sq_pushroottable(vm);
	SQInteger value = 0;
	return SQ_SUCCEEDED(sq_call(vm, 1, SQTrue, SQTrue)) && sq_gettype(vm, -1) == OT_INTEGER &&
	       SQ_SUCCEEDED(sq_getinteger(vm, -1, &value)) && value == expected;
}

int main() {
	const struct { const char* code; SQInteger expected; } cases[] = {
		{"return _intsize_", 4},
		{"local a = [1, 2]; local b = clone a; for(local i=0;i<32;i++) b.insert(1,i); return a.len()+b[1]+b[33]", 35},
		{"local a = []; a.append(42); a.extend(a); return a[1]", 42},
		{"local a = [{x=42}]; local b=clone a; a.clear(); return b[0].x", 42},
		{"class Fallback { function read() { return _intsize_; } }\nreturn Fallback().read()", 4},
		{"class Hooks { x = 1; function _get(k) {return x;} function _set(k,v) {x=v;} }\n"
		 "class Child extends Hooks {}\nlocal a=Child(); a.missing=42; return a.missing", 42},
		{"return 2147483647 + 1", INT32_MIN},
		{"return 0x80000000 - 1", INT32_MAX},
		{"return 65536 * 65536", 0},
		{"return 0x80000000 / -1", INT32_MIN},
		{"return 0x80000000 % -1", 0},
		{"return -0x80000000", INT32_MIN},
		{"return 1 << 32", 1},
		{"return -1 >>> 1", INT32_MAX},
		{"return 0x80000000 >> 31", -1},
		{"return 2147483647 > 0x80000000 ? 1 : 0", 1},
		{"return \"2147483648\".tointeger()", INT32_MIN},
		{"return (2147483648.0).tointeger()", INT32_MIN},
		{"local x = {}\nx = 7; local t = {}\nt[x] <- 42; return t[7]", 42},
		{"local f = function(a = 3) {return a + 1;}\nreturn f()", 4},
	};
	HSQUIRRELVM vm = sq_open(256);
	if (!vm) return 1;
	HSQUIRRELVM child = sq_newthread(vm, 128);
	bool ok = child && check(child, "return _intsize_", 4);
	for (const auto& c : cases) {
		if (!check(vm, c.code, c.expected)) {
			std::fprintf(stderr, "Failed: %s (expected %d)\n", c.code, int(c.expected));
			ok = false;
		}
	}
	sq_close(vm);
	return ok ? 0 : 1;
}
