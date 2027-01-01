[back to index](../README.md#classes-and-structs)

# Threads and the tree store

A program can read JSON on more than one thread. Three parts make this safe: a parser object for each thread,
the `tree-lock` option, and the gc pause rule. This page gives the rules for each part, the rules of the line
server, and the parts that are not safe on two threads.

## A parser object for each thread

A parse clears and fills the members of its parser object. Two threads that parse with one object at the same
time corrupt the heap. Each generated parser has two static functions:

```
static json_parser& instance();         // one object for the process
static json_parser& thread_instance();  // one object for each thread
```

- `instance()` gives the same object on each thread. Use it on one thread only, or set the options of the
  parser on it, for example `set_dynamic_grow`.
- `thread_instance()` gives a `thread_local` object of the calling thread. Each object owns its grammar. The
  generated function `make_thread_grammar()` builds it from the static tables of the parser. It also gives the
  grammar a copy of the regular analysis of one prototype grammar, so each thread computes no analysis. The
  copy has no DFA state, because a scan adds DFA states to it. All objects share the
  nonterminal table `nts()`, and a parse only reads this table. A call with a name that is not in the table,
  such as `add_dynamic` or the generated `id`, adds the name to `nts()`. Make this call before a second thread
  starts.
- A parse adds productions to its grammar: the char-class productions and the dynamic productions. These
  productions are the run-time range of the grammar, from `runtime_base_` to the end of `G`. A setup call that
  adds productions, such as `add_dynamic`, first cuts this range with `clear_runtime()`.
- A binarized parse adds the temporaries `__B_0`, `__B_1`, and so on. They go into the run-time name table of
  the grammar, not into `nts()`. Their ids start at `grammar::runtime_nt_base`.
- A tree that keeps a `__B_` node must not outlive its grammar. The literal of the node points to the run-time
  name table of the grammar. The shaping removes these nodes.
- The JSON reader (`format::json::tree::get`) uses
  `json_parser::thread_instance()`. The parser of the grammar variant `nonfinite` is `thread_local` too, with
  its own grammar copy for each thread.
- The REPL evaluator base (`repl_evaluator_base::run_statements`) uses
  `repl_parser_t::thread_instance()` for each REPL text parse. Turn `tree-lock` on before a second thread evals.
  The FTXUI REPL evaluates on its own worker thread, so a program that parses on its main thread before the REPL
  turns `tree-lock` on. `tgf connect` does this before it opens its session.
  Run each eval of a session inside an `options_scope` of the repository of that session.
- Each function of `format::iri` uses `iri_parser::thread_instance()`. Turn `tree-lock` on before a second
  thread calls one.
- Two threads that each print a report must not share one output stream without a lock of their own.

While `tree_store_lock` is off, the tree store of each node type keeps the id of the thread that is inside it.
Each entry into the store checks the id: `bintree::get()`, `geth()`, the gc, the counts of the store,
and the hook of `lcrs_tree` (`get()`, `set_hook()`, `reset_hook()` and `is_hooked()`). The hook is a part of the
checked store. A parse holds the check of its node type from its start to
its end. When a second thread enters while another thread is inside, the second
thread writes `tree store: two threads at the same time with tree_store_lock off` to stderr and stops the
process with `std::abort()`. It stops before it changes the store. The check also works in a build with
`NDEBUG`. A program that uses the store on one thread at a time passes, also on new threads one after the other,
as the FTXUI REPL does. While `tree_store_lock` is on, the lock protects the store, and the check does nothing.

## tree-lock

All threads share the tree store of each node type. The option `tree-lock` turns on a shared mutex for the
store, the gc and the hooks. Turn it on at the start of the program, before the second thread starts:

```
[[maybe_unused]] static const bool tree_lock_on = (tree_store_lock = true);
```

A program of the parser can also set it by name. See [tree_option_set and tree-lock](options.md#tree_option_set-and-tree-lock).

The lock of the store (`tree_lock`) serves a waiting writer before a new reader. So a thread that holds the
shared lock must not take it again, because it deadlocks while a writer waits.

## The forest nodes of each thread

A parse forest does not use the tree store for its nodes. Each thread has its own set of forest nodes:

- A forest node handle (`forest<pnode>::node`) points into the set of the thread that made it. Two threads do
  not share forest nodes. Two equal nodes of two threads still compare as equal.
- A handle can go to another thread, and it can live after the end of its thread. Its set stays while a
  handle points into it.
- A new handle and the release of a handle take no lock of the tree store. A copy and a release change only
  an atomic count of the set.
- The set of a thread drops its nodes when the last handle into it goes. When the last handle goes on another
  thread, the next new handle of the owner thread drops them.

## The gc pause rule

The gc keeps a node only when an `htref` or a gc pause holds it. A raw `tref` on the stack of a thread is no
root, so a gc on another thread can free its nodes. The rule:

- A thread holds a raw `tref` only inside a `bintree<T>::gc_pause`.
- A value that lives after the pause is an `htref`. Take it with `geth()` inside the pause.
- Any thread can call `gc()` or `gc_if_grown()` outside its own pauses.
- A gc does nothing while any thread holds a pause. `gc_if_grown()` also skips.
- Keep each pause short, for one read and its use. A thread that is always inside a pause stops the gc, and the
  store grows.
- `format::json::tree::gc_if_grown()` collects two stores: the JSON nodes and the parse trees of `json_parser`.
  Each `parser<char, char32_t>` puts its parse trees into the same parse tree store `bintree<pnode_type<char,
  char32_t>>`. So hold a raw `tref` of such a parse tree inside a `bintree<pnode>::gc_pause` when another thread
  can call it.
- The JSON reader `format::json::tree::get(std::string_view)` and `repl_evaluator_base::run_statements` hold
  this pause for their parse trees.

```
using jt = format::json::tree;
const std::string text = R"({"a":[1,2]})";
htref kept;
{
	bintree<format::json::node>::gc_pause pause;
	auto r = jt::get(std::string_view(text));
	if (r.has_value()) {
		std::cout << jt::get(r.value()).to_str() << '\n';
		kept = jt::geth(r.value());
	}
}
jt::gc_if_grown();
```

A pause nests. With `tree-lock` on, a pause waits for a gc that runs, and the gc sees each open pause.

## The line server

The line server follows the gc pause rule. It holds a pause from the parse of each line until the handler call
returns, around each other handler call, around each closure of `line_server_post`, and around each place that
makes a JSON tree for a log line or a reply. It runs `gc_if_grown()` after the lines, outside its pauses.

A handler that gives work to a worker thread follows these rules:

1. A worker never calls a method of `reply_sink`. It gives its reply to the io loop with `line_server_post`.
2. A posted closure holds no raw `tref`. The gc can run between the post and the call. The worker gives the reply
   as an `htref` that it took inside its own pause, as text, or as its own C++ values.
3. A posted closure holds no reference to the handler or to the sink. It holds a `std::shared_ptr` to a state that
   the handler shares, and it checks that state on the io loop. `on_close` sets the state to closed. Both run on
   the io loop, so they need no other lock.
4. After `on_close` returns, the server erases the connection, so the sink and the handler can be gone. A
   closure that runs later finds the state closed and drops its reply.
5. `line_server_post` gives false when no server runs. The worker then drops its reply. It can destroy an
   `htref` on its own thread, because `tree-lock` is on.
6. On the io loop, call `hold()` before a worker starts. Release each hold after the reply, a failed computation,
   or a failed thread start. Each graceful close, including orderly EOF with `eof_ends_line`, waits for all holds
   and queued output. Without a hold, EOF keeps its usual behavior.
7. The handler stops its workers or lets them finish without the sink. It does not wait in `on_close` for a
   worker that waits for the io loop, because that is a deadlock.

A detected error, timeout, or server stop closes the session despite its holds. The write timeout applies only
while output waits. An empty hold has no write deadline. The idle timeout still applies, unless disabled.
Orderly TCP EOF can mean a half-close, so it waits for held replies. A later failed write can detect a lost peer.
Holds do not reset the idle clock. An unmatched `release()` is a caller error.

The pure virtual methods `hold()` and `release()` require each external sink implementation to add both methods.
Consumers must rebuild. In raw mode, save the sink in `on_text()`, because raw mode skips `on_open()`.

```
using jt = format::json::tree;
struct worker_handler : session_handler {
	std::shared_ptr<std::atomic<reply_sink*>> sink
		= std::make_shared<std::atomic<reply_sink*>>(nullptr);
	std::vector<std::thread> workers;
	void on_open(tref, reply_sink& out) override {
		*sink = &out;
	}
	void on_line(tref request, reply_sink& out) override {
		std::string text = jt::get(request).to_str();
		out.hold();
		try {
			workers.emplace_back([s = sink, text] {
				htref reply;
				try {
					bintree<format::json::node>::gc_pause pause;
					auto r = jt::get(std::string_view(text));
					if (r.has_value()) reply = jt::geth(r.value());
				} catch (...) { reply = {}; }
				line_server_post([s, reply] {
					reply_sink* o = s->load();
					if (!o) return;
					try {
						if (reply) o->write(reply->get());
					} catch (...) { o->release(); throw; }
					o->release();
				});
			});
		} catch (...) { out.release(); throw; }
	}
	void on_close() override { *sink = nullptr; }
	~worker_handler() override { for (auto& w : workers) w.join(); }
};
```

## What is not safe on two threads

- A parse forest without `tree-lock`. Turn `tree-lock` on before a second thread, because a parse holds the
  use check of the tree store. Then two threads can each build a parse forest, for example with
  `tree-path forest` and `get_forest()`. The JSON reader makes no forest.
- The traversal caches of a slot traversal. `pre_order<node>` and `post_order<node>` with `slot != 0` keep a
  static cache for each node type, with no lock. Run them on one thread at a time. The JSON reader uses slot 0
  only.
- One grammar object that two parsers use on two threads. A parse writes into the run-time range of its
  grammar. Give each thread its own grammar, as `thread_instance()` does. `instance()` uses one static grammar,
  so use it on one thread at a time.

## The check

The preset `release-tsan` builds `release-tests` with the thread sanitizer in `build/release-tsan`. It does not
change the flags of `build/release`. Build the target of a test, then run the test under the sanitizer:

```
./dev preset release-tsan --target doctest_json_threads
TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1 ctest --test-dir build/release-tsan -j 1 -R doctest_json_threads
```

`tests/doctest_json_threads.cpp` reads JSON on four threads while a fifth thread runs the gc.
`tests/doctest_grammar_threads.cpp` parses on four threads, each with its own grammar: a binarized grammar and
a grammar with char classes. `tests/doctest_forest_threads.cpp` builds parse forests on two and three threads,
and moves forest node handles to another thread and past the end of their thread.
`tests/net/doctest_line_server_limits.cpp` runs a worker that posts its reply. A run under the sanitizer needs much more
memory than a normal run, so run one test at a time.

The runtime of the sanitizer defines the global `operator new`. So a test that replaces `operator new` keeps the one of
the sanitizer in this build, and skips each case that needs a failed or a counted allocation. Its thread cases run.
