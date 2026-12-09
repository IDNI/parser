// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__STRING_OUT_H__
#define __IDNI__PARSER__UTILITY__STRING_OUT_H__
#include <ios>
#include <ostream>
#include <streambuf>
#include <string>
#include <utility>

namespace idni {

/// An output stream into a string that gives std::bad_alloc for a failed
/// allocation. The stringbuf of libc++ hides that failure and the stream
/// then throws std::ios_base::failure, so a report gives no out_of_memory.
class string_out : public std::ostream {
	struct buffer : std::streambuf {
		std::string s;
		int_type overflow(int_type c) override {
			if (!traits_type::eq_int_type(c, traits_type::eof()))
				s.push_back(traits_type::to_char_type(c));
			return traits_type::not_eof(c);
		}
		std::streamsize xsputn(const char* p, std::streamsize n) override {
			s.append(p, static_cast<std::string::size_type>(n));
			return n;
		}
	};
	buffer b;
public:
	string_out() : std::ostream(nullptr) {
		rdbuf(&b);
		exceptions(std::ios::badbit);
	}
	string_out(const string_out&) = delete;
	string_out& operator=(const string_out&) = delete;
	std::string str() const { return b.s; }
	void str(std::string s) { b.s = std::move(s); }
};

} // namespace idni
#endif // __IDNI__PARSER__UTILITY__STRING_OUT_H__
