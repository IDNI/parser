// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__PARSER_STRINGS_H__
#define __IDNI__PARSER__PARSER_STRINGS_H__

#include <string_view>

#include "defs.h"

#ifdef TAU_PARSER_MEASURE_COUNTERS
#	include <vector>
#endif

namespace idni::diagnostics { struct report; }

namespace idni::parser_strings {

using id_t = idni::int_t;

#define PARSER_DIAG_COUNTERS(X) \
	X(inner_loop_iterations,      "inner loop iterations") \
	X(inner_loop_iterations_max,  "inner loop iterations max") \
	X(complete_calls,             "complete calls") \
	X(predict_calls,              "predict calls") \
	X(predict_inserts,            "predict inserts") \
	X(predict_lookahead_skips,    "predict lookahead skips") \
	X(scan_calls,                 "scan calls") \
	X(scan_cc_calls,              "scan cc calls") \
	X(regular_analyses,           "regular analyses") \
	X(regular_scan_runs,          "regular scan runs") \
	X(regular_scan_repeats,       "regular scan repeated predictions") \
	X(regular_scan_ends,          "regular scan ends") \
	X(regular_scan_steps,         "regular scan DFA steps") \
	X(regular_scan_states,        "regular scan DFA states") \
	X(regular_class_tests,        "regular class code point tests") \
	X(regular_end_drops,          "regular end filter dropped ends") \
	X(regular_end_dropped,        "regular end filter dropped advances") \
	X(regular_end_kept,           "regular end filter kept advances") \
	X(regular_longest_rules,      "regular longest end rules") \
	X(regular_longest_dropped,    "regular longest end dropped ends") \
	X(regular_span_parses,        "regular span parses") \
	X(regular_span_failures,      "regular span parse failures") \
	X(regular_span_us,            "regular span parse microseconds") \
	X(regular_span_direct,        "regular span direct builds") \
	X(regular_span_direct_fallbacks, "regular span direct fallbacks") \
	X(regular_span_emitted,       "regular span emitter builds") \
	X(dynamic_grow_calls,         "dynamic grow calls") \
	X(s_max_per_pos,              "s max per pos") \
	X(t_size_peak,                "t size peak") \
	X(gc_live_counts,             "gc live counts") \
	X(gc_live_uncounts,           "gc live uncounts") \
	X(gc_dead_rules,              "gc dead rules") \
	X(gc_dead_waiters,            "gc dead waiters") \
	X(gc_live_size_peak,          "gc live size peak") \
	X(conjunction_attempts,       "conjunction attempts") \
	X(conjunction_failures,       "conjunction failures") \
	X(suffix_seeds,               "suffix probe seeds") \
	X(fromS_writes,               "fromS writes") \
	X(fromS_reads,                "fromS reads") \
	X(s_total_remaining,          "S total remaining") \
	X(gc_collected,               "gc collected") \
	X(gcready_size_final,         "gcready size final") \
	X(gc_live_size_final,         "gc live size final") \
	X(bintree_get_hits,           "bintree get() hits") \
	X(bintree_get_misses,         "bintree get() misses") \
	X(bintree_geth_calls,         "bintree geth() calls") \
	X(bintree_nodes,              "bintree nodes, global across all parsers") \
	X(replace_nodes,              "replace_nodes") \
	X(replacing_nodes,            "replacing nodes") \
	X(total_replacements,         "Total replaced count") \
	X(lr0_runs,                   "lr0 runs") \
	X(lr0_accepts,                "lr0 accepts") \
	X(lr0_entries,                "lr0 entries") \
	X(lr0_entry_items,            "lr0 items of the entries") \
	X(lr0_items,                  "lr0 fallback items") \
	X(lr0_states,                 "lr0 states") \
	X(lr0_new_states,             "lr0 new states") \
	X(lr0_transitions,            "lr0 transitions") \
	X(lr0_chart_kb,               "lr0 chart kb") \
	X(lr0_chart_peak_kb,          "lr0 chart peak kb") \
	X(lr0_dead_origins,           "lr0 dead origins") \
	X(lr0_compactions,            "lr0 compactions") \
	X(error_replay_items,         "error replay items") \
	X(trees2_visits,              "trees2 visited nodes") \
	X(error_replay_positions,     "error replay positions")

// Well-known diagnostic label strings. Positive ids are O(1) lookups via
// str(label). Unknown/dynamic labels are stored per-report with negative ids.
#define LABELS(X) \
	X(root,               "root") \
	X(grammar_load,       "grammar load") \
	X(parse,              "parse") \
	X(parsing,            "parsing") \
	X(tgf_parse,          "tgf parse") \
	X(tgf_build,          "tgf build") \
	X(preprocess,         "preprocess") \
	X(build_bintree,      "build bintree") \
	X(build_forest,       "build forest") \
	X(reconstruct_forest, "reconstruct forest") \
	X(reconstruct_bintree,"reconstruct bintree") \
	X(line,               "line") \
	X(col,                "col") \
	X(name,               "name") \
	X(from,               "from") \
	X(to,                 "to") \
	X(loc,                "loc") \
	X(value,              "value") \
	X(type_name,          "type name") \
	X(path,               "path") \
	X(size,               "size") \
	X(exit_code,          "exit code") \
	X(timeout,            "timeout") \
	X(stopped,            "stopped") \
	X(limit,              "limit") \
	X(expected,           "expected") \
	X(actual,             "actual") \
	X(time_point,         "time point") \
	X(width,              "width") \
	PARSER_DIAG_COUNTERS(X) \
	X(conjunction_attempts_by_head, "conjunction attempts by head") \
	X(conjunction_failures_by_head, "conjunction failures by head") \
	X(lr0_items_by_head,  "lr0 fallback items by head") \
	X(rss_before,         "rss before") \
	X(rss_after,          "rss after") \
	X(peak_rss_before,    "peak rss before") \
	X(peak_rss_after,     "peak rss after") \
	X(lr0_recognizer,     "lr0 recognizer") \
	X(lr0_rss_before,     "lr0 rss before") \
	X(lr0_peak_rss_after, "lr0 peak rss after") \
	X(input_length,       "input length") \
	X(position_count,     "position count") \
	X(shaped_tree,        "shaped tree") \
	X(extract_graph,      "extract graph") \
	X(inline_grammar,     "inline grammar") \
	X(extract_tree2,      "extract tree2") \
	X(trim,               "trim") \
	X(inline_nodes,       "inline nodes") \
	X(inline_paths,       "inline paths") \
	X(trim_terminals,     "trim terminals") \
	X(offset,             "offset") \
	X(byte,               "byte") \
	X(port,               "port") \
	X(error_number,       "errno") \
	X(depth,              "depth") \
	X(digits,             "digits") \
	X(index,              "index") \
	X(generated_name,     "generated name") \
	X(reason,             "reason") \
	X(option,             "option") \
	X(rule,               "rule") \
	X(component,          "component") \
	X(chain,              "chain") \
	X(files,              "files") \
	X(target,             "target")

// Human-readable labels for idni::diagnostics::code values.
// Sentence form: capital first word, trailing period.
#define CODE_LABELS(X) \
	X(unknown,                  "Unknown.") \
	X(invalid_argument,         "Invalid argument.") \
	X(internal_error,           "Internal error.") \
	X(io_error,                 "I/O error.") \
	X(type_error,               "Type error.") \
	X(unsupported_operation,    "Unsupported operation.") \
	X(invalid_state,            "Invalid state.") \
	X(not_found,                "Not found.") \
	X(missing_type_information, "Missing type information.") \
	X(invalid_input_stream,     "Invalid input stream.") \
	X(invalid_output_stream,    "Invalid output stream.") \
	X(invalid_memory_access,    "Invalid memory access.") \
	X(out_of_range,             "Out of range.") \
	X(unsat,                    "Unsatisfiable.") \
	X(solver_error,             "Solver error.") \
	X(parse_error,              "Parse error.") \
	X(runtime_error,            "Runtime error.") \
	X(unknown_char_class,       "Unknown character class.") \
	X(no_grammar,               "No grammar.") \
	X(server_path,              "Server path.") \
	X(invalid_utf8,             "Invalid UTF-8.") \
	X(out_of_memory,            "Out of memory.") \
	X(entropy_unavailable,      "Entropy unavailable.") \
	X(locked,                   "Locked.") \
	X(link_refused,             "Link refused.") \
	X(stopped,                  "Stopped.") \
	X(warning,                  "Warning.") \
	X(info,                     "Info.") \
	X(info_micros,              "Time.") \
	X(info_kb,                  "Memory.") \
	X(info_count,               "Count.") \
	X(info_scope,               "Scope.")

struct label {
	enum : id_t { none = 0,
#define E(nm, s) nm,
		LABELS(E)
#undef E
		count };
};


struct code_label {
	enum : id_t { none = 0,
#define E(nm, s) nm,
		CODE_LABELS(E)
#undef E
		count };
};

// id_t → string_view for well-known labels (used by diagnostics::report).
inline constexpr std::string_view str(id_t i) {
	constexpr std::string_view table[] = { "",
#define S(nm, s) s,
		LABELS(S)
#undef S
	};
	return static_cast<size_t>(i) < std::size(table) ? table[i] : table[0];
}

// id_t → string_view for diagnostic code labels.
inline constexpr std::string_view str_code(id_t i) {
	constexpr std::string_view table[] = { "",
#define S(nm, s) s,
		CODE_LABELS(S)
#undef S
	};
	return static_cast<size_t>(i) < std::size(table) ? table[i] : table[0];
}

// Linear scan: string → label id. Used only for interning at report boundaries.
inline id_t label_of(std::string_view sv) {
	if (sv.empty()) return 0;
	for (id_t i = 1; i < label::count; ++i)
		if (str(i) == sv) return i;
	return 0;
}

struct messages {
	using sv = std::string_view;
	static constexpr sv cannot_open_file            = "Cannot open file";
	static constexpr sv cannot_write_file           = "Cannot write file";
	static constexpr sv cannot_resolve_path         = "Cannot resolve the path";
	static constexpr sv import_source_missing       = "Imported source is missing";
	static constexpr sv invalid_file_import         =
		"Use one nonempty quoted path with @use \"PATH\" "
		"[as NAME [with RULE as NAME, ...]]";
	static constexpr sv use_with_no_rule            =
		"A name of the with list of @use names no rule of the used file";
	static constexpr sv use_with_name_taken         =
		"A name of the with list of @use is a rule head of the grammar "
		"that uses the file";
	static constexpr sv use_prefix_name_taken       =
		"Two used files with the same prefix have a rule head with the "
		"same name";
	static constexpr sv use_file_elsewhere          =
		"Only @use takes a quoted path with as";
	static constexpr sv use_with_again              =
		"A second @use of a file with the same prefix needs the with "
		"list of the first @use";
	static constexpr sv rule_head_prefix            =
		"A rule head or a label cannot have a prefix with ::";
	static constexpr sv file_import_cycle           = "A file import makes a cycle";
	static constexpr sv file_import_name_taken      =
		"Two used files have the same logical name";
	static constexpr sv home_of_user_unsupported    =
		"Only ~ and ~/ name the home folder, not ~<user>";
	static constexpr sv loading_grammars_unavailable =
		"Loading grammars is not available in a specialized REPL";
	static constexpr sv unproductive_nonterminal = "Unproductive nonterminal";
	static constexpr sv nonterminal_cpp_keyword =
		"A nonterminal is a C++ keyword, so the generated code renames it";
	static constexpr sv nonterminal_prefix_id_taken =
		"The C++ name of a nonterminal with :: is the name of another "
		"nonterminal, so the generated code renames it";
	static constexpr sv nonterminal_generator_name =
		"A nonterminal name is used by the generated code, so the "
		"generated code renames it";
	static constexpr sv builders_need_rule_descriptions =
		"The builders need the rule descriptions of a TGF load with the "
		"option describe-rules";
	static constexpr sv ast_need_rule_descriptions =
		"The AST views need the rule descriptions of a TGF load with the "
		"option describe-rules";
	static constexpr sv printer_need_rule_descriptions =
		"The printer needs the rule descriptions of a TGF load with the "
		"option describe-rules";
	static constexpr sv projection_need_rule_descriptions =
		"The shaping projection needs the rule descriptions of a TGF load "
		"with the option describe-rules";
	static constexpr sv printer_no_tree = "The printer got no tree";
	static constexpr sv printer_lost_choice =
		"The shaped tree does not tell apart two forms of the removed text, "
		"so the printer writes the first form. Give each alternative a "
		"label to keep the form";
	static constexpr sv printer_no_description =
		"The rule has no description, and the shaping can remove text "
		"below it, so the printer writes only the kept children";
	static constexpr sv printer_removed_data =
		"The shaping removes the text of a class or of a conjunction, so "
		"the printer cannot write it";
	static constexpr sv printer_lost_inline =
		"The rule inlines a rule with no description or itself, so the "
		"printer has no form for it";
	static constexpr sv printer_no_match =
		"The children of the node match no form of its rule";
	static constexpr sv printer_ambiguity_node =
		"The tree holds an ambiguity node, so the printer cannot choose "
		"one text";
	static constexpr sv printer_guard_class =
		"The guards of the printer change a derived class that the printer "
		"tests. Give the grammar the same guards";
	static constexpr sv ast_unrecoverable_field =
		"The shaped tree does not keep the bounds of the field, so the "
		"view has no accessor for it";
	static constexpr sv ast_lost_inline =
		"The rule inlines a rule with no description or itself, so its "
		"view has no accessor";
	static constexpr sv ast_conditional_path =
		"A path inline matches only in some trees, so the view has no "
		"accessor";
	static constexpr sv ast_lost_string_body =
		"The shaping removes the body of the string, so the view has no "
		"accessor";
	static constexpr sv ast_unrecoverable_literal =
		"The shaped tree does not tell the literal optional or repeat "
		"apart, so the view has no accessor for it";
	static constexpr sv ast_wrong_kind =
		"The node has another kind than the view";
	static constexpr sv ast_guard_layouts =
		"The guarded alternatives of the rule give another layout for "
		"one guard, so the view has no accessor";
	static constexpr sv ast_ambiguity_node =
		"The node is an ambiguity node, which has no view";
	static constexpr sv ast_not_a_number =
		"The text of the node is no number";
	static constexpr sv ast_number_range =
		"The number of the node is out of the range of the type";
	static constexpr sv builders_skip_alternative =
		"The builders make no function for an alternative with a "
		"negation or a conjunction";
	static constexpr sv builders_need_label =
		"The builders make no function for a rule with a group that "
		"needs a label";
	static constexpr sv builders_skip_dynamic =
		"The builders make no function for a @dynamic rule";
	static constexpr sv empty_grammar = "The grammar has no production";
	static constexpr sv gen_terminal_type_unusable =
		"A parse with this terminal type does not compile. "
		"Use char, char32_t, bool or an alias";
	static constexpr sv gen_char_type_unusable =
		"A parse with this char type does not compile. "
		"Use char or an alias of char";
	static constexpr sv highlight_option_needs_own_grammar =
		"Only a highlighter that compiles its own grammar sets an option";
	// character class load errors
	static constexpr sv unknown_char_class     = "unknown character class";
	static constexpr sv char_class_old_name    =
		"renamed character class used by its old name";
	static constexpr sv char_class_listed_again =
		"renamed character class listed again";
	static constexpr sv char_class_name_twice  =
		"character class name used twice";
	static constexpr sv char_class_range_reversed =
		"character class range ends before it starts";
	static constexpr sv char_class_range_too_high =
		"character class range ends above the terminal type";
	static constexpr sv char_class_range_terminal =
		"character class range needs char or char32_t terminals";
	static constexpr sv char_class_range_end =
		"character class range end is not one Unicode scalar value";
	static constexpr sv char_class_range_byte =
		"character class range end of a char grammar is not one byte:"
		" write a byte above 0x7F as \\xHH";
	// generated table load errors
	static constexpr sv prod_table_end =
		"A generated table ends inside a production";
	static constexpr sv prod_table_no_conjunct =
		"A generated table holds a production with no conjunct";
	static constexpr sv prod_table_empty_conjunct =
		"A generated table holds a conjunct with no literal";
	static constexpr sv prod_table_guard =
		"A generated table names a guard that it does not hold";
	static constexpr sv prod_table_lookahead =
		"A generated table holds an unknown lookahead";
	static constexpr sv prod_table_literal =
		"A generated table holds an unknown kind of literal";
	static constexpr sv prod_table_nonterminal =
		"A generated table names a nonterminal that it does not hold";
	static constexpr sv prod_table_terminal =
		"A generated table names a terminal that it does not hold";
	static constexpr sv prod_table_null =
		"A generated table holds a null literal with an index";
	static constexpr sv preprocess               = "preprocess";
	static constexpr sv unknown_directive        = "Unknown directive";
	static constexpr sv unknown_directive_argument =
		"Unknown directive argument";
	static constexpr sv unknown_highlight_type =
		"Unknown highlight type";
	static constexpr sv highlight_variant_form =
		"A highlight variant needs a head rule and a treemr pattern";
	static constexpr sv unknown_highlight_variant_rule =
		"The head rule of the highlight variant is not defined";
	static constexpr sv dynamic_names_need_semicolon =
		"Dynamic directive names must be separated by ';', not ','.";
	static constexpr sv dynamic_empty_value =
		"A value of a dynamic nonterminal is empty";
	static constexpr sv dynamic_invalid_utf8 =
		"A value of a dynamic nonterminal is not valid UTF-8";
	static constexpr sv invalid_variant_profile =
		"A variant profile is name : guards";
	static constexpr sv variant_defined_twice =
		"The variant is defined twice";
	static constexpr sv unknown_variant =
		"The grammar defines no such variant";
	static constexpr sv unknown_escape_profile =
		"Unknown escape profile. Use tgf, json, c_like or csv";
	static constexpr sv escape_not_in_profile =
		"The escape profile does not allow this escape";
	static constexpr sv api_form =
		"An api directive is name. or name :shape, key=value, ... .";
	static constexpr sv api_unknown_shape =
		"Unknown api shape. Use map, list, string, number, bool_true, "
		"bool_false, null or raw";
	static constexpr sv api_unknown_option =
		"The api shape does not take the option";
	static constexpr sv api_option_twice =
		"The api directive gives the option twice";
	static constexpr sv api_missing_option =
		"The api shape needs the option";
	static constexpr sv api_bad_value =
		"The api option does not take the value";
	static constexpr sv api_unknown_profile =
		"Unknown api decode profile. Use text or json";
	static constexpr sv api_target_twice =
		"A second api directive names the same target";
	static constexpr sv api_unknown_target =
		"The grammar has no rule of the api target";
	static constexpr sv api_shape_mismatch =
		"The rule does not have the form of the api shape";
	static constexpr sv api_no_node =
		"The shaping removes the node of the api target";
	static constexpr sv api_text_removed =
		"The shaping removes text that the api shape needs";
	static constexpr sv api_no_field =
		"The api option names no field of the rule";
	static constexpr sv api_not_unique =
		"The api option names a field with more than one place";
	static constexpr sv api_bad_role =
		"The api field cannot take its role. A key and a value occur "
		"exactly once, and a key has a text";
	static constexpr sv api_excluded_needed =
		"A view reads the rule that the api directive excludes";
	// chart field limits
	static constexpr sv input_too_long =
		"Input is longer than the largest parse position";
	static constexpr sv too_many_productions =
		"Grammar has too many productions";
	static constexpr sv too_many_conjuncts =
		"Production has too many conjuncts";
	static constexpr sv too_many_literals =
		"Conjunct has too many literals";
	static constexpr sv negation_cycle_possible =
		"Negations can form a cycle on one span";
	static constexpr sv negation_cycle_empty =
		"Negations form a cycle on the empty string";
	static constexpr sv negation_cycle_span =
		"Negations form a cycle on one span of the input";
	static constexpr sv lr0_accept_differs =
		"The recognizer with LR(0) states and the item engine differ";
	// lookahead errors
	static constexpr sv lookahead_shape =
		"A lookahead must be the one conjunct of its own production";
	static constexpr sv lookahead_argument =
		"A lookahead argument must match one character or be a regular "
		"rule that is not nullable, and a lookbehind argument must match "
		"one character";
	static constexpr sv long_lookahead_no_dfa =
		"The argument of a long lookahead has no DFA match";
	static constexpr sv lookahead_rejected =
		"The enabled productions reject the argument of a lookahead";
	static constexpr sv not_regular =
		"A nonterminal of @regular is not regular";
	static constexpr sv regular_span_failed =
		"The scanned span does not parse with its original rule";
	static constexpr sv char_class_above_differs =
		"The predicate of a character class differs from its hint above U+10FFFF";
	static constexpr sv char_class_hint_below =
		"A hint of a character class has a bound below U+110000";
	static constexpr sv char_class_hint_reversed =
		"A hint range of a character class ends before it starts";
	static constexpr sv char_class_hint_invalid =
		"A hint range of a character class holds the invalid value";
	static constexpr sv regular_span_direct_differs =
		"The direct build of a scanned span gives another tree than its parse";
	static constexpr sv negation_in_sequence =
		"A negation must be a conjunct of a production, as in "
		"`a => b & ~c.`";
	static constexpr sv negation_only =
		"A start production with negations only accepts each input "
		"that no negation matches";
	static constexpr sv negation_only_below_start =
		"A production with negations only has no span to check, so give "
		"it a positive conjunct, as in `a => b & ~c.`";
	static constexpr sv lookahead_negated =
		"A negation of a lookahead is not allowed";
	static constexpr sv lookahead_no_effect =
		"A lookahead under an optional or a repetition has no effect";
	// REPL command errors
	static constexpr sv unknown_command        = "Unknown command";
	static constexpr sv statement_failed       = "The statement failed";
	// a yes or no question of the REPL front
	static constexpr sv answer_read_failed     =
		"Cannot read the answer from stdin";
	static constexpr sv answer_input_ended     =
		"The input ended before an answer";
	static constexpr sv answer_cancelled       =
		"The question was closed without an answer";
	static constexpr sv secret_read_failed     =
		"Cannot read the secret from stdin";
	static constexpr sv secret_console_echo    =
		"Cannot turn off the echo of the console";
	static constexpr sv secret_terminal_mode   =
		"Cannot read the terminal attributes";
	static constexpr sv secret_terminal_echo   =
		"Cannot turn off the echo of the terminal";
	static constexpr sv secret_rest_stays      =
		"The next read can get typed bytes of the secret";
	static constexpr sv secret_echo_stays      =
		"The echo of the terminal can stay off";
	static constexpr sv secret_echo_on         =
		"The screen can show the secret, because the echo stays on";
	static constexpr sv secret_too_long        =
		"The secret is longer than the limit";
	static constexpr sv input_read_failed      =
		"Cannot read the input from stdin";
	static constexpr sv stdin_binary_failed    =
		"Cannot read stdin in binary mode";
	static constexpr sv json_int_too_long       =
		"A JSON integer has more digits than the limit";
	static constexpr sv json_too_deep           =
		"A JSON value nests deeper than the limit";
	static constexpr sv json_lone_surrogate     =
		"A JSON string holds a lone surrogate";
	static constexpr sv json_nonfinite          =
		"A JSON number is NaN or an infinity";
	static constexpr sv json_integer_text       =
		"The text is no canonical decimal integer";
	static constexpr sv json_invalid_number     =
		"The text is no JSON number in the range of a double";
	static constexpr sv xml_mismatched_tag        =
		"The end tag name does not match the start tag";
	static constexpr sv xml_duplicate_attribute   =
		"An attribute name appears more than once on one element";
	static constexpr sv xml_invalid_comment       =
		"A comment must not contain two adjacent hyphens";
	static constexpr sv xml_cdata_end_in_text     =
		"Character data must not contain the CDATA close sequence";
	static constexpr sv xml_encoding_not_utf8     =
		"The XML declaration names an encoding other than UTF-8";
	static constexpr sv xml_duplicate_entity      =
		"The internal subset declares the same entity twice. The first declaration wins";
	static constexpr sv xml_undeclared_entity     =
		"An entity reference names no declared entity";
	static constexpr sv xml_entity_cycle          =
		"An entity refers to itself through its replacement text";
	static constexpr sv xml_entity_expansion_too_long =
		"The entity references include more bytes than the limit";
	static constexpr sv xml_lt_in_attribute_entity =
		"An entity in an attribute value has a '<' in its replacement text";
	static constexpr sv xml_entity_markup         =
		"An entity in content has markup in its replacement text, and the reader reads text only";
	static constexpr sv xml_entity_bad_reference  =
		"The replacement text of an entity has an '&' that does not start a reference";
	static constexpr sv xml_too_deep              =
		"An XML element nests deeper than the limit";
	static constexpr sv xml_invalid_char_ref      =
		"A numeric character reference names a character that XML forbids";
	static constexpr sv xml_no_document           =
		"The input is not a well-formed XML document";
	static constexpr sv xml_input_too_long        =
		"The XML input is longer than the limit";
	static constexpr sv xml_pi_target_xml         =
		"A processing instruction must not use the xml target name";
	static constexpr sv xml_unbound_prefix        =
		"A name uses a namespace prefix that no declaration in scope binds";
	static constexpr sv xml_reserved_namespace    =
		"A name or a declaration uses a reserved namespace prefix or namespace name wrongly";
	static constexpr sv xml_empty_prefix_binding  =
		"A namespace declaration binds a prefix to an empty namespace name";
	static constexpr sv xml_name_not_qname        =
		"A name breaks the rules of namespaces for the place of the name";
	static constexpr sv xml_duplicate_expanded_attribute =
		"Two attributes of one element have the same namespace name and local name";
	static constexpr sv xml_invalid_base          =
		"A base IRI is not an IRI reference";
	static constexpr sv xml_relative_base         =
		"An xml:base value is relative, and no absolute base IRI is in scope";
	static constexpr sv xml_base_too_long         =
		"The base IRIs of the document have more bytes than the limit";
	// wait errors
	static constexpr sv wait_out_of_range       =
		"The wait time is below zero or above the limit";
	static constexpr sv wait_unsupported        =
		"This WebAssembly build cannot wait, link it with -sJSPI";
	// request budget errors
	static constexpr sv budget_capacity         =
		"The capacity of a request budget is not a number of at least 1";
	static constexpr sv budget_refill           =
		"The refill of a request budget is not a number above zero";
	// decimal integer text errors
	static constexpr sv decimal_text            =
		"The text is no decimal integer";
	static constexpr sv decimal_range           =
		"The decimal integer is out of the range";
	static constexpr sv decimal_limits          =
		"The lowest value is above the highest value";
	static constexpr sv secret_signals_unwatched =
		"Cannot watch the signals of the terminal";
	// a REPL text that goes on in the next line
	static constexpr sv incomplete_input       = "incomplete input";
	static constexpr sv input_ends_in_statement =
		"The input ends inside an incomplete statement";
	static constexpr sv no_grammar_loaded      =
		"no grammar loaded, use load";
	// the status part of the REPL prompt without a grammar
	static constexpr sv prompt_no_grammar      = "(no grammar loaded)";
	static constexpr sv server_path_forbidden  =
		"File paths are not allowed in a server session";
	static constexpr sv line_too_long          =
		"Line is longer than the limit";
	// server session errors
	static constexpr sv too_many_sessions      = "Too many sessions";
	static constexpr sv unknown_session        = "Unknown session id";
	static constexpr sv session_attached       =
		"Session already has a client";
	static constexpr sv session_start_failed   = "Could not start a session";
	static constexpr sv connection_gone        =
		"The connection to the server is gone";
	static constexpr sv session_memory_failed  =
		"Could not set the session memory limit";
	static constexpr sv spawner_exited         =
		"The session spawner stopped, so a new session cannot start";
	// the server log event of a dead spawner
	static constexpr sv spawner_exit_event     = "spawner-exit";
	// server start and log errors
	static constexpr sv bad_address            =
		"Invalid listen address";
	static constexpr sv bind_failed            =
		"Could not bind the listen port";
	static constexpr sv port_in_use            = "Port is in use";
	static constexpr sv listen_failed          =
		"Could not listen on the port";
	static constexpr sv log_write_failed       =
		"Could not write a session log";
	static constexpr sv session_memory_unsupported =
		"The session memory limit is not supported on this platform";
	static constexpr sv serve_failed           =
		"The server stopped with an error";
	// client errors
	static constexpr sv connect_failed         =
		"Could not connect to the session";
	static constexpr sv connect_resolve_failed =
		"Could not resolve the server host";
	static constexpr sv connect_idn_unsupported =
		"This system cannot resolve a non-ASCII host name";
	static constexpr sv connect_server_failed  =
		"Could not connect to the server";
	static constexpr sv statement_outside_input =
		"The statement is outside the parsed input.";
	static constexpr sv answer_without_result  =
		"The server answer has no command result.";
	// line net
	static constexpr sv net_bad_address        =
		"Invalid server address, use <scheme>://<host>[:<port>], "
		"<scheme>s://<host>[:<port>], "
		"<host>[:<port>], [<ipv6>][:<port>], <scheme>+unix://<path>, "
		"a socket path, ws://<host>[:<port>][/<path>] or "
		"wss://<host>[:<port>][/<path>]";
	static constexpr sv net_path_too_long      =
		"The socket path is over the system limit";
	static constexpr sv net_bind_failed        =
		"Could not bind the listen address";
	static constexpr sv net_peer_refused       =
		"The peer user is not the server user";
	static constexpr sv net_server_user_refused =
		"The server runs as another user than the expected user";
	static constexpr sv net_server_user_unknown =
		"Could not read the user of the server";
	static constexpr sv net_bad_server_user    =
		"Invalid expected server user, use a decimal user id on Unix "
		"or a SID text on Windows";
	static constexpr sv net_pipe_owner_refused =
		"The pipe has another owner than the user of the server, so the "
		"server does not use it";
	static constexpr sv net_pipe_owner_unknown =
		"Could not read the owner of the pipe, so the server does not use it";
	static constexpr sv net_own_user_unknown   =
		"Could not read the user of this process";
	static constexpr sv net_pipe_name_form     =
		"A pipe name must have the form \\\\.\\pipe\\<name>, and the name "
		"holds only the characters A-Z a-z 0-9 . _ - and does not end in "
		"a dot";
	static constexpr sv net_origin_refused     =
		"The WebSocket origin is not allowed";
	static constexpr sv net_login_refused      =
		"Login refused";
	static constexpr sv net_login_wait         =
		"Too many failed logins, try again later";
	static constexpr sv net_raw_lines_authenticate =
		"raw_lines and authenticate do not go together, "
		"a raw line server has no login line";
	static constexpr sv net_raw_lines_challenge =
		"raw_lines and authenticate_challenge do not go together, "
		"a raw line server has no login line";
	static constexpr sv net_authenticate_challenge_twice =
		"authenticate and authenticate_challenge do not go together, "
		"set one login check only";
	static constexpr sv net_raw_line_ends_needs_raw_lines =
		"raw_line_ends needs raw_lines, a JSON line has no line end";
	static constexpr sv net_line_too_long      =
		"The line is over the limit";
	static constexpr sv net_connection_lost    =
		"The connection is gone";
	static constexpr sv net_line_has_line_end  =
		"The line holds a line end or a NUL byte";
	static constexpr sv net_challenge_missing  =
		"The server sent no challenge line before the connect timeout, "
		"so the client sends no proof";
	static constexpr sv net_challenge_expected =
		"The first line of the server is no challenge line, so the client "
		"sends no proof";
	static constexpr sv net_challenge_answer_not_object =
		"The answer to the challenge is no JSON object";
	static constexpr sv net_challenge_unexpected =
		"The server sent a challenge line, and the client has no "
		"answer_challenge";
	static constexpr sv net_read_timeout       =
		"No line arrived before the read timeout";
	static constexpr sv net_read_stopped       =
		"The read stopped on request before a line arrived";
	static constexpr sv net_fd_frame_invalid =
		"A descriptor frame needs one byte or more and 3 descriptors or less";
	static constexpr sv net_fd_send_failed =
		"Could not send the descriptor frame";
	static constexpr sv net_fd_receive_failed =
		"Could not receive the descriptor frame";
	static constexpr sv net_fd_too_many =
		"The descriptor frame carries more descriptors than the receiver allows";
	static constexpr sv net_transport_not_built =
		"The transport is not in this build";
	static constexpr sv net_no_trusted_ca =
		"No trusted CA certificates are available";
	static constexpr sv net_bad_ca_file =
		"The CA file holds no usable certificate";
	static constexpr sv net_tls_untrusted =
		"The server certificate is not trusted";
	static constexpr sv net_tls_host_mismatch =
		"The server certificate does not match the host";
	static constexpr sv net_tls_handshake_failed =
		"The TLS handshake failed";
	static constexpr sv net_remote_needs_tls =
		"A remote address needs TLS";
	static constexpr sv net_remote_serve_needs_tls =
		"A remote server address needs TLS";
	static constexpr sv net_tls_check_failed =
		"The TLS check of the address failed";
	static constexpr sv net_remote_listener_needs_tls =
		"A listener on a remote address needs TLS";
	static constexpr sv net_tls_needs_tcp =
		"TLS is available on a tcp or websocket address only";
	static constexpr sv net_tls_needs_certificate =
		"A secure address needs a certificate file and a key file";
	static constexpr sv net_tls_bad_certificate =
		"The certificate file holds no usable certificate";
	static constexpr sv net_tls_bad_key =
		"The key file holds no usable private key";
	static constexpr sv net_tls_key_mismatch =
		"The private key does not match the certificate";
	static constexpr sv net_hmac_failed =
		"Could not compute the HMAC";
	static constexpr sv core_dumps_stay_on     =
		"Could not turn off core dumps";
	static constexpr sv memory_reads_stay_open =
		"Other processes can read the memory of this process";
	static constexpr sv debugger_attach_stays_open =
		"Could not refuse the attach of a debugger";
	static constexpr sv page_lock_unsupported  =
		"Could not lock the secret pages in memory";
	static constexpr sv dontdump_unsupported   =
		"Could not keep the secret pages out of a core dump";
	// load and reload command results
	static constexpr sv reload_succeeded       = "Grammar reloaded";
	static constexpr sv reload_failed          = "Grammar reload failed";
	// JSON API request errors
	static constexpr sv missing_field          = "Missing field";
	static constexpr sv invalid_field_type     = "Invalid field type";
	static constexpr sv invalid_source_name    =
		"A source name must be relative, not empty and with no NUL byte";
	static constexpr sv request_not_object     =
		"The request is not a JSON object";
	static constexpr sv request_no_handler     =
		"The request has no handler";
	static constexpr sv invalid_symbol         = "Invalid symbol";
	static constexpr sv invalid_help_argument  = "Invalid help argument";
	// escape decode errors
	static constexpr sv escape_trailing         = "Trailing escape character.";
	static constexpr sv escape_lone_delimiter   = "Lone delimiter not doubled.";
	static constexpr sv escape_x_need           = "\\x must be followed by hex digits.";
	static constexpr sv escape_x_overflow       = "\\x value exceeds 0xFF.";
	static constexpr sv escape_u4_need_4        = "\\u requires exactly 4 hex digits.";
	static constexpr sv escape_u4_high_no_low   = "High surrogate not followed by low surrogate.";
	static constexpr sv escape_u4_lo_need_4     = "Low surrogate escape requires 4 hex digits.";
	static constexpr sv escape_u4_bad_low       = "High surrogate not followed by valid low surrogate.";
	static constexpr sv escape_u4_lone_low      = "Lone low surrogate.";
	static constexpr sv escape_u4_invalid       = "\\u value is not a valid Unicode scalar.";
	static constexpr sv escape_U8_need_8        = "\\U requires exactly 8 hex digits.";
	static constexpr sv escape_U8_invalid       = "\\U value is not a valid Unicode scalar.";
	static constexpr sv escape_octal_scalar     = "Octal value is not a valid Unicode scalar.";
	static constexpr sv escape_octal_overflow   = "Octal byte value exceeds 0xFF.";
	static constexpr sv escape_invalid_utf8     = "Invalid UTF-8.";
	// secret memory errors
	static constexpr sv secret_out_of_memory =
		"The system gives no pages for the secret.";
	static constexpr sv entropy_unavailable =
		"The entropy source of the system gives no random bytes.";
	static constexpr sv random_source_empty =
		"The random source is empty.";
	// options repository errors
	static constexpr sv option_already_exists = "Option already exists";
	static constexpr sv command_already_exists = "Command already exists";
	static constexpr sv option_short_name_taken =
		"Two options use the same short name on one command";
	static constexpr sv option_command_default_kind =
		"The default of a command has another kind than the option";
	static constexpr sv option_global_default =
		"A default on the global surface does not apply";
	static constexpr sv option_value_kind =
		"The value has another kind than the option";
	static constexpr sv option_not_found = "Unknown option";
	static constexpr sv option_bad_value =
		"The option does not take the value";
	static constexpr sv option_env_bad_value =
		"The option does not take the value of the environment variable";
	static constexpr sv option_env_read_failed =
		"Cannot read the environment variable";
	static constexpr sv option_missing_argument =
		"Missing argument for option";
	static constexpr sv option_unknown_command = "Unknown command";
	static constexpr sv option_second_command =
		"Only one command is allowed";
	static constexpr sv option_no_such_input =
		"Invalid command, or no such file or URL";
	static constexpr sv code_outside_program_bands =
		"The code is outside the program code bands";
	static constexpr sv code_registered_twice =
		"The code is registered twice";
	static constexpr sv code_without_label = "The code has no label";
};

// The rules of decimal integer text, as the label rule names them.
struct decimal_rule {
	using sv = std::string_view;
	static constexpr sv empty         = "empty";
	static constexpr sv not_digit     = "not a digit";
	static constexpr sv leading_zero  = "leading zero";
	static constexpr sv negative_zero = "negative zero";
	static constexpr sv below_lowest  = "below the lowest value";
	static constexpr sv above_highest = "above the highest value";
};

struct counters {
#define PARSER_DIAG_COUNTER_FIELD(id, str) size_t id = 0;
	PARSER_DIAG_COUNTERS(PARSER_DIAG_COUNTER_FIELD)
#undef PARSER_DIAG_COUNTER_FIELD
#ifdef TAU_PARSER_MEASURE_COUNTERS
	// indexed by the nonterminal of the head
	std::vector<size_t> head_conjunction_attempts, head_conjunction_failures,
		head_lr0_items;
#endif
};

void flush_counters(idni::diagnostics::report& r, const counters& c);

} // namespace idni::parser_strings


#include "parser_strings.tmpl.h"

#endif // __IDNI__PARSER__PARSER_STRINGS_H__
