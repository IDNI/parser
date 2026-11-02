// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__SECRET_BYTES_H__
#define __IDNI__PARSER__UTILITY__SECRET_BYTES_H__

#include <cstddef>
#include <span>
#include <string_view>

#include "diagnostics.h"

namespace idni {

/// Bytes of one secret: a private key, a password or a token.
/// It has no copy, no stream output and no JSON conversion, so a secret
/// cannot reach a log, a report or a reply by accident.
struct secret_bytes {
	secret_bytes() = default;
	/// Clears the bytes before it frees them.
	~secret_bytes();

	secret_bytes(const secret_bytes&) = delete;
	secret_bytes& operator=(const secret_bytes&) = delete;
	/// A move leaves @p that empty.
	secret_bytes(secret_bytes&& that) noexcept;
	secret_bytes& operator=(secret_bytes&& that) noexcept;

	/// A secret of @p n zero bytes, for a random fill or a derived key. An
	/// @p n of 0 gives an empty secret with no pages.
	[[nodiscard]] static diagnostics::result<secret_bytes> zeroed(size_t n);
	/// A secret with the bytes of @p text. The caller clears its own copy.
	/// An empty @p text gives an empty secret with no pages.
	[[nodiscard]] static diagnostics::result<secret_bytes> copy_of(
		std::string_view text);

	/// Adds one byte, for a prompt that reads key by key. False, with the
	/// bytes as they were, when the system gives no pages.
	[[nodiscard]] bool try_push_back(char c) noexcept;
	/// Drops the last byte and wipes it. Nothing happens when empty.
	void pop_back() noexcept;
	/// Clears the whole block and makes the size 0.
	void clear() noexcept;

	[[nodiscard]] std::span<const std::byte> bytes() const noexcept
		{ return { data_, size_ }; }
	/// Write access to the bytes. The span is valid until the next
	/// try_push_back, pop_back, clear or move, and until the end of the secret.
	[[nodiscard]] std::span<std::byte> mutable_bytes() noexcept
		{ return { data_, size_ }; }
	/// For a parser of the secret text. Keep the view inside one call.
	[[nodiscard]] std::string_view view() const noexcept
		{ return { reinterpret_cast<const char*>(data_), size_ }; }
	[[nodiscard]] size_t size() const noexcept { return size_; }
	[[nodiscard]] bool empty() const noexcept { return size_ == 0; }
	/// False when the system refused to lock the pages, so they can go to
	/// swap. A lock does not go to a forked child, so the value has no
	/// meaning there. docs/secrets.md gives the limit of locked memory.
	[[nodiscard]] bool locked() const noexcept { return locked_; }
	/// False when the system cannot keep the pages out of a core dump.
	[[nodiscard]] bool no_dump() const noexcept { return no_dump_; }
	/// False when the system cannot give a forked child zero pages in
	/// place of the secret, for example Linux before 4.14. A child reads
	/// zero bytes with the old size, so a child must not use the secret.
	[[nodiscard]] bool wiped_on_fork() const noexcept
		{ return wiped_on_fork_; }

private:
	/// Own pages: locked (mlock or VirtualLock), MADV_DONTDUMP and
	/// MADV_WIPEONFORK, so the bytes stay out of swap, out of a core dump
	/// and out of a forked child.
	std::byte* data_ = nullptr;
	size_t size_ = 0;
	size_t capacity_ = 0;
	bool locked_ = false;
	bool no_dump_ = false;
	bool wiped_on_fork_ = false;
};

/// Appends to @p bytes for a writer that needs push_back(char), such as
/// append_hex. After a failed allocation it drops each later byte, so read
/// @p failed at the end.
struct secret_bytes_sink {
	secret_bytes& bytes;
	bool failed = false;
	void push_back(char c) noexcept {
		if (!failed && !bytes.try_push_back(c)) failed = true;
	}
};

/// True when @p a and @p b hold the same bytes. The time depends only on
/// the sizes, so a token check gives no timing hint. In a forked child,
/// secrets of one size compare as equal, see wiped_on_fork().
bool constant_time_equal(std::span<const std::byte> a,
	std::span<const std::byte> b) noexcept;

} // namespace idni

#include "secret_bytes.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__SECRET_BYTES_H__
