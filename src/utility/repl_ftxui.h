// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__REPL_FTXUI_H__
#define __IDNI__PARSER__UTILITY__REPL_FTXUI_H__

#include <atomic>
#include <condition_variable>
#include <functional>
#include <list>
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

	/// Runs a function with the terminal of the screen restored.
	using restore_fn = std::function<void(const std::function<void()>&)>;

	/// @p print_above_frame runs a function that prints whole lines in the
	/// place of the last frame, and the next frame starts below them.
	/// @p frame_fits tells whether the last frame has the terminal size.
	repl_eval_widget(evaluator_t& evaluator, restore_fn restore,
		restore_fn print_above_frame, std::function<bool()> frame_fits);
	~repl_eval_widget();

	bool active() const;
	auto render() const;
	void start(ftxui::ScreenInteractive* screen, std::string text,
		int cursor, bool store, bool allow_incomplete,
		completion_fn completion);
	void handle_custom_event();
	void request_clear();
	/// Ends the loop for the worker and asks its command to stop. True when
	/// the command ends within @p time.
	bool ends_within(std::chrono::seconds time);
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
	void worker_loop();
	/// Wait until the worker has no evaluation.
	void wait_eval();
	void stop_worker();

	evaluator_t& evaluator_;
	restore_fn restore_;
	restore_fn print_above_frame_;
	std::function<bool()> frame_fits_;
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
	// One worker runs all evaluations: thread_instance() allows a second
	// thread only with tree-lock on, and copies the grammar for each thread.
	std::thread worker_;
	std::mutex eval_mutex_;
	std::condition_variable eval_cv_;
	std::function<void()> eval_job_;
	bool eval_queued_ = false;
	bool eval_busy_ = false;
	bool worker_exit_ = false;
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

/// The FTXUI front, with the API of repl<evaluator_t>. An interactive
/// evaluation runs on a worker thread, so the FTXUI loop can show progress.
/// docs/repl.md gives the contract of evaluator_t and the key order.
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
	/// prompt on the others, both padded to one width of @p max columns at
	/// most.
	std::string gutter(size_t row, size_t max);
	/// The columns that the widest input line leaves for the gutter. An
	/// input that is too wide still leaves the last word of the prompt.
	size_t gutter_max() const;
	void apply_eval_result(int result, const std::string& text,
		int cursor, bool store, bool allow_incomplete);
	void drop_typed_keys();
	/// Ends the loop of the screen, also over a later restore.
	void request_end();
	/// Runs @p fn with the terminal of the screen restored.
	void restore_io(const std::function<void()>& fn);
	/// Runs @p print, which prints whole lines, with the terminal restored.
	/// The lines take the place of the last frame, and the next one starts
	/// below them, also when no draw comes between two calls.
	void print_above_frame(const std::function<void()>& print);
	/// The next line of a pipe. An LF, a CR or a CR LF ends it, as in the
	/// legacy front. False at the end of the input.
	bool read_pipe_line(std::string& line);
	/// Drops the LF of a CR LF that ended the statement, so a question
	/// reads no empty line.
	void drop_line_feed();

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
	/// The input rows and the cursor row of the last frame. The keys of one
	/// batch change the input with no draw, so the input does not tell them.
	size_t frame_rows_ = 1, frame_cursor_row_ = 0;
	/// The terminal size of the last frame. After a resize, the keys wait
	/// for a frame of the new size, because the old frame can wrap or move.
	int frame_columns_ = 0, frame_lines_ = 0;
	bool keys_wait_frame_ = false;
	bool frame_fits() const;
	/// The keys typed during an evaluation, for the input after it. A list
	/// moves no string, so the wipe of an entry leaves no copy.
	std::list<ftxui::Event> typed_keys_;
	/// The loop drops each key around the secret dialog.
	bool drop_keys_ = false;
	/// The last line of a pipe ended with a CR.
	bool cr_ended_ = false;

	ftxui::ScreenInteractive* screen_ = nullptr;
	// The install of a restore clears the quit of the loop, so an end
	// stays requested until the loop returns.
	bool end_requested_ = false;
	// A restore after the loop installs the screen with no loop to end it.
	bool loop_running_ = false;
};

} // namespace idni

#include "repl_ftxui.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__REPL_FTXUI_H__
