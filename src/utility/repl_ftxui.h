// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__REPL_FTXUI_H__
#define __IDNI__PARSER__UTILITY__REPL_FTXUI_H__

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <streambuf>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "repl.h"
#include "repl_history.h"

namespace ftxui { class ScreenInteractive; struct Event; }

namespace idni {

class thread_routing_streambuf;

template <typename evaluator_t>
struct repl_eval_widget {
	using completion_fn = std::function<void(int, const std::string&, int,
		bool, bool)>;

	explicit repl_eval_widget(evaluator_t& evaluator);

	bool active() const;
	auto render() const;
	void start(ftxui::ScreenInteractive* screen, std::string text,
		int cursor, bool store, bool allow_incomplete,
		completion_fn completion);
	void handle_custom_event();
	void request_clear();
	void shutdown();
	/// Run @p fn on the loop thread after the output so far is printed,
	/// and wait for it. @p fn may run a nested FTXUI loop, which suspends
	/// this screen itself. False when the loop ended before @p fn ran.
	bool run_on_loop(const std::function<void()>& fn);
	/// Ask @p screen to draw again. Any thread may call it.
	void request_redraw(ftxui::ScreenInteractive* screen);
	/// Ask the evaluation that runs now to stop. The next one starts
	/// without the request.
	void request_stop();
	bool stop_requested() const;

private:
	void finish();
	/// Post @p task to the loop thread with the ticker paused, and wait.
	/// False when the loop ended before @p task ran.
	bool post_and_wait(const std::function<void()>& task);
	void post_event(ftxui::ScreenInteractive* screen,
		bool from_ticker = false);
	/// Print what the worker wrote, with the terminal restored.
	void drain_output(bool flush_partial);

	evaluator_t& evaluator_;
	ftxui::ScreenInteractive* screen_ = nullptr;
	completion_fn completion_;
	std::atomic<bool> active_{false};
	std::atomic<bool> done_{false};
	std::atomic<bool> ticker_running_{false};
	std::atomic<bool> clear_requested_{false};
	std::atomic<bool> stop_requested_{false};
	// The ticker posts no event while the terminal is restored.
	std::atomic<bool> ticker_paused_{false};
	// Held around each post from another thread and each restore of the
	// terminal, because Uninstall resets the sender that a post reads.
	std::mutex screen_io_mutex_;
	// The screen drops each post after the end of its loop, so the end
	// also ends a wait. Both change under screen_io_mutex_.
	std::condition_variable loop_cv_;
	bool loop_ended_ = false;
	std::thread worker_;
	std::thread ticker_;
	int result_ = 0;
	std::string text_;
	int cursor_ = 0;
	bool store_ = false;
	bool allow_incomplete_ = false;
	size_t spinner_frame_ = 0;
	std::chrono::steady_clock::time_point started_{};
	std::streambuf* saved_cout_buf_ = nullptr;
	std::streambuf* saved_cerr_buf_ = nullptr;
	// What the worker wrote, in the order it wrote it: each run of text
	// with whether it went to the error stream.
	std::vector<std::pair<bool, std::string>> written_;
	std::mutex written_mutex_;
	std::unique_ptr<thread_routing_streambuf> out_tsb_;
	std::unique_ptr<thread_routing_streambuf> err_tsb_;
	std::unique_lock<std::mutex> stream_lock_;
};

/// What an evaluator's optional `on_repl_key(key)` hook asks the REPL to do
/// with a single keypress: pass it to normal editing, swallow it, or submit
/// `line` through eval() as if typed (used for single-key prompts).
struct repl_key_action {
	enum kind_t { pass_through, consume, submit } kind = pass_through;
	std::string line{};
};

/// FTXUI-based REPL.
///
/// Same api as `repl<evaluator_t>` (see repl.h):
/// evaluator_t must provide `idni::diagnostics::result<int> eval(const std::string&)`,
/// with a status code always carried as a value (0 = ok, 1 = exit,
/// 2 = incomplete) and a valueless result meaning the command failed; and a
/// `repl_front* front` or a `repl_ftxui<evaluator_t>* r_ftx` back-pointer
/// (declare this struct a friend if it is private).
///
/// Optionally, evaluator_t may provide
/// `repl_key_action on_repl_key(const std::string& key)`: when present it is
/// consulted for each keypress before normal editing (key is "enter",
/// "ctrl-c", "escape", or the character), enabling single-key prompts.
///
/// Should be in parity with `repl<>`: same key bindings, history
/// behaviour and file format, multiline continuation and pipe-mode fallback.
/// Interactive evaluation runs on a worker thread so the FTXUI loop can show
/// progress and live output. The keys typed during an evaluation go to the
/// input line after it, in their order. Pipe mode remains synchronous.
template <typename evaluator_t>
struct repl_ftxui : repl_front {
	repl_ftxui(evaluator_t& re, std::string prompt = "> ",
	           const repl_history_policy& history = {});

	/// Runs the REPL.  Interactive on a TTY, plain getline loop otherwise.
	/// The report holds every failed write of the history file.
	diagnostics::result<int> run();

	/// Sets the prompt (used by the evaluator's reprompt()).
	void set_prompt(const std::string& p) override;
	/// Sets the prompt of the lines after the first while the input is
	/// incomplete; empty (the default) indents them under the prompt.
	void set_continuation_prompt(const std::string& p) override;

	/// Clears the terminal while the interactive screen is temporarily restored.
	void clear() override;

	/// Asks in a dialog below the last output that shows a star for each
	/// character, or reads a line with read_secret() in pipe mode. No page
	/// for the secret gives out_of_memory at Enter, with no byte kept.
	diagnostics::result<secret_bytes> ask_secret(const std::string& prompt)
		override;

	/// Asks in a dialog below the last output, or reads a line with
	/// read_yes_no() in pipe mode.
	diagnostics::result<bool> ask_yes_no(const std::string& prompt) override;

	/// Ctrl-C during the current command, or a SIGINT in pipe mode.
	bool stop_requested() override;

private:
	diagnostics::result<int> run_interactive();
	diagnostics::result<int> run_pipe();

	void history_up();
	void history_down();
	void history_first();
	void history_last();

	void set_input(const std::string& s); ///< replace input, cursor to end
	void clear_input();                   ///< empty input, cursor to 0

	diagnostics::result<void> store_history(const std::string& s);
	std::mutex& prompt_mutex() { return prompt_mutex_; }
	/// Gutter of input row `row`: the prompt on the first, the continuation
	/// prompt on the others, both padded to one width.
	std::string gutter(size_t row);
	void apply_eval_result(int result, const std::string& text,
		int cursor, bool store, bool allow_incomplete);

	evaluator_t& re_;
	repl_eval_widget<evaluator_t> eval_widget_;
	std::string  prompt_;
	std::string  continuation_prompt_;
	mutable std::mutex prompt_mutex_;
	repl_history history_;
	// The failed history writes of the interactive loop, whose event
	// handlers return no report.
	diagnostics::report history_report_;

	std::string input_text_;     ///< current edit buffer (may be multiline)
	int         cursor_pos_ = 0; ///< cursor index within input_text_
	/// The keys typed during an evaluation, for the input after it.
	std::vector<ftxui::Event> typed_keys_;

	ftxui::ScreenInteractive* screen_ = nullptr;
};

} // namespace idni

#include "repl_ftxui.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__REPL_FTXUI_H__
