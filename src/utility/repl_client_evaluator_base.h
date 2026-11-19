// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__REPL_CLIENT_EVALUATOR_BASE_H__
#define __IDNI__PARSER__UTILITY__REPL_CLIENT_EVALUATOR_BASE_H__

#include <concepts>
#include <cstddef>
#include <memory>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>

#include "net/line_client.h"
#include "net/line_transport.h"
#include "utility/repl_evaluator_base.h"

namespace idni {

template <typename P, size_t S, typename O = repl_base_options,
	typename E = repl_evaluator_base<P, S, O>>
struct repl_client_evaluator_base : E {
	static_assert(std::derived_from<E, repl_evaluator_base<P, S, O>>);
	using trv = typename E::trv;
	enum class opening { accept, replay, reject };

	template <typename... Args>
	explicit repl_client_evaluator_base(std::ostream& out, Args&&... args);
	~repl_client_evaluator_base() override;

	bool open(const connect_options& client, std::string_view command = "new");

protected:
	virtual diagnostics::result<std::unique_ptr<line_transport>> open_transport(
		const connect_options& client, std::string_view command, htref& first);
	virtual opening accept_opening(tref response, diagnostics::report& rep);
	virtual void open_failed(diagnostics::report& rep);

	diagnostics::result<void> exchange(std::string_view line, std::string& answer);
	tref server_state() const;
	line_transport* transport();
	void close();
	void keep_state(tref response);

	std::ostream& out_;
	htref hello_;
	format::json::read_options read_{};

private:
	static void read_failed(diagnostics::report& rep, read_status status);
	std::unique_ptr<line_transport> link_;
	htref state_ = format::json::tree::geth(
		format::json::tree::build_object({}));
};

} // namespace idni

#include "repl_client_evaluator_base.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__REPL_CLIENT_EVALUATOR_BASE_H__
