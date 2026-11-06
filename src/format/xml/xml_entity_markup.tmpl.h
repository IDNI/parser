// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__XML_ENTITY_MARKUP_TMPL_H__
#define __IDNI__PARSER__FORMAT__XML_ENTITY_MARKUP_TMPL_H__

#include <functional>

#include "../../parser.h"
#include "xml_parser.generated.h"

inline ::idni::grammar<char, char32_t>& markup_content_grammar() {
	static ::idni::grammar<char, char32_t> g = [] {
		namespace d = xml_parser_data;
		static ::idni::prods<char, char32_t> start{
			d::nts()(static_cast<size_t>(xml_parser::nonterminal::content)) };
		return ::idni::grammar<char, char32_t>(d::nts(), d::productions(),
			start, d::char_classes(), d::grammar_options());
	}();
	return g;
}

inline ::idni::parser<char, char32_t>& markup_content_parser() {
	static ::idni::parser<char, char32_t> p(markup_content_grammar(),
		xml_parser_data::make_parser_options());
	return p;
}

// The content tree of a replacement text, or nullptr when it is not content.
inline tref parse_entity_markup(std::string_view text) {
	auto& p = markup_content_parser();
	auto r = p.parse(text.data(), text.size());
	if (!r.found || !r.has_single_parse_tree()) return nullptr;
	return r.get_shaped_tree2();
}

inline size_t entity_active_depth(const entity_table& table) {
	size_t d = 0;
	for (bool a : table.active)
		if (a) ++d;
	return d;
}

// Each entity is read one time, so shared references cost no exponential work.
inline bool text_needs_markup_entities(std::string_view raw,
	entity_table& table)
{
	using reach = entity_table::reach;
	struct frame {
		std::string_view text;
		size_t i = 0;
		size_t entity = SIZE_MAX;
	};
	std::vector<reach>& known = table.markup_reach;
	known.resize(table.entities.size(), reach::unknown);
	// An open entity is on the stack, so a reference to it is a cycle.
	enum class visit : unsigned char { none, open, done };
	std::vector<visit> state(table.entities.size(), visit::none);
	std::vector<size_t> done;
	bool cycle = false;
	std::vector<frame> stack{ { raw, 0, SIZE_MAX } };
	while (!stack.empty()) {
		frame& f = stack.back();
		if (f.i >= f.text.size()) {
			if (f.entity != SIZE_MAX) {
				state[f.entity] = visit::done;
				done.push_back(f.entity);
			}
			stack.pop_back();
			continue;
		}
		if (f.text[f.i] != '&') {
			++f.i;
			continue;
		}
		const size_t amp = f.i;
		const size_t semi = f.text.find(';', amp + 1);
		if (semi == std::string_view::npos) {
			++f.i;
			continue;
		}
		const std::string_view ent = f.text.substr(amp + 1, semi - amp - 1);
		f.i = semi + 1;
		if (ent.empty() || ent[0] == '#') continue;
		if (predefined_entity(ent)) continue;
		const auto it = table.index.find(ent);
		if (it == table.index.end()) continue;
		const size_t e = it->second;
		if (state[e] == visit::open) {
			cycle = true;
			continue;
		}
		if (state[e] == visit::done || known[e] == reach::plain) continue;
		if (known[e] == reach::markup || table.entities[e].markup_body) {
			known[e] = reach::markup;
			for (const frame& g : stack)
				if (g.entity != SIZE_MAX) known[g.entity] = reach::markup;
			return true;
		}
		state[e] = visit::open;
		stack.push_back({ table.entities[e].replacement, 0, e });
	}
	// A result next to a cycle can miss markup behind the open entity.
	if (!cycle)
		for (size_t e : done) known[e] = reach::plain;
	return false;
}

struct xml_read_ctx {
	using pnode = xml_parser::pnode;
	using built_map = subtree_unordered_map<pnode, tref>;
	using split_map = std::unordered_map<tref, trefs>;
	diagnostics::result<tref>& R;
	entity_table& entities;
	name_scope& scope;
	const source_map& source;
	const read_options& o;
	// The maps of the document, or of the markup inclusion that runs now.
	built_map* built;
	split_map* split;
	// The document code point of the outermost entity reference, or SIZE_MAX.
	size_t ref_cp = SIZE_MAX;

	std::function<bool(tref)> open_element;
	// The transform of each node kind except char_data.
	std::function<bool(tref)> transform_node;
};

// One frame of the expansion of a char_data node of the document.
struct content_frame {
	// pieces: a char_data node, text: a replacement text with no markup,
	// markup: the cached content tree of a replacement text.
	enum class kind { pieces, text, markup };
	kind k = kind::pieces;
	// The frame that takes the result, SIZE_MAX for the document.
	size_t owner = SIZE_MAX;
	size_t entity = SIZE_MAX;
	size_t ref_cp = SIZE_MAX;
	size_t saved_ref_cp = SIZE_MAX;
	size_t scope_frames = 0;
	tref node = nullptr;
	trefs kids;
	size_t i = 0;
	std::string_view raw;
	// Walk items of the markup tree: true for the transform after the children.
	std::vector<std::pair<tref, bool>> pending;
	// Each inclusion has its own maps, because a cached tree repeats its nodes.
	xml_read_ctx::built_map built;
	xml_read_ctx::split_map split;
	std::string chunk;
	trefs out;
};

// The code point of a "]]>" in the text of @p p, if any.
inline std::optional<size_t> cdata_end_in(tref p) {
	const std::string raw = char_data_raw(p);
	const size_t at = raw.find("]]>");
	if (at == std::string::npos) return std::nullopt;
	return start_of(p) + count_code_points(std::string_view(raw).substr(0, at));
}

// The nodes of the char_data node @p p of the document. Text and markup
// entities expand on one stack of frames, with no call back into this
// function, so a deep chain of entities uses no native stack.
inline diagnostics::result<trefs> expand_content(tref p, xml_read_ctx& ctx) {
	using frame = content_frame;
	using kind = content_frame::kind;
	diagnostics::result<trefs> R;
	const auto nt = [](xml_parser::nonterminal n) {
		return static_cast<size_t>(n);
	};
	if (const auto at = cdata_end_in(p); at) {
		const auto pa = ctx.source.pos(*at);
		return R.with_error(code::parse_error,
			parser_strings::messages::xml_cdata_end_in_text,
			{ pa[0], pa[1], pa[2] });
	}
	bool has_ref = false;
	for (tref c : parse_tree::get(p).children())
		if (parse_tree::get(c).is(nt(xml_parser::nonterminal::reference)))
			has_ref = true;
	const std::string raw = char_data_raw(p);
	if (!has_ref || !text_needs_markup_entities(raw, ctx.entities)) {
		auto tx = expand_xml_refs(raw, ctx.source, start_of(p),
			white_space::text, ctx.entities);
		if (!tx.has_value()) {
			R.append(std::move(tx).report());
			return R;
		}
		return std::move(R).with_value(
			trefs{ tree::build_text(std::move(tx.value())) });
	}
	xml_read_ctx::built_map* const doc_built = ctx.built;
	xml_read_ctx::split_map* const doc_split = ctx.split;
	const size_t doc_ref_cp = ctx.ref_cp;
	std::vector<frame> st;
	auto unwind = [&] {
		for (const frame& f : st)
			if (f.entity != SIZE_MAX) ctx.entities.active[f.entity] = false;
		for (const frame& f : st) {
			if (f.k != kind::markup) continue;
			while (ctx.scope.frames.size() > f.scope_frames) ctx.scope.close();
			break;
		}
		st.clear();
		ctx.built = doc_built;
		ctx.split = doc_split;
		ctx.ref_cp = doc_ref_cp;
	};
	auto fail_at = [&](code c, std::string_view msg, std::string_view name,
		size_t at, size_t depth = 0, size_t limit = 0)
	{
		unwind();
		const auto pa = ctx.source.pos(at);
		if (limit != 0)
			R.error(c, msg, { pa[0], pa[1], pa[2],
				{ label::name, name }, { label::depth, depth },
				{ label::limit, limit } });
		else R.error(c, msg, { pa[0], pa[1], pa[2],
			{ label::name, name }, { label::depth, depth } });
	};
	auto flush = [](frame& s) {
		if (s.chunk.empty()) return;
		s.out.push_back(tree::build_text(s.chunk));
		s.chunk.clear();
	};
	auto push_pieces = [&](tref node, size_t owner, size_t ref_cp) {
		frame f;
		f.k = kind::pieces;
		f.owner = owner;
		f.ref_cp = ref_cp;
		f.node = node;
		for (tref c : parse_tree::get(node).children()) f.kids.push_back(c);
		st.push_back(std::move(f));
	};
	auto push_children = [](frame& f, tref node) {
		trefs ch;
		for (tref c : parse_tree::get(node).children())
			if (parse_tree::get(c).is_nt()) ch.push_back(c);
		for (auto it = ch.rbegin(); it != ch.rend(); ++it)
			f.pending.push_back({ *it, false });
	};
	// A reference to @p ent at the document code point @p pos. The text goes
	// to the pieces frame @p sink. False after an error.
	auto reference = [&](std::string_view ent, size_t pos, size_t sink) {
		if (const auto ch = predefined_entity(ent); ch) {
			st[sink].chunk += *ch;
			return true;
		}
		const auto it = ctx.entities.index.find(ent);
		if (it == ctx.entities.index.end()) {
			if (ctx.entities.must_declare()) {
				fail_at(code::not_found,
					parser_strings::messages::xml_undeclared_entity,
					ent, pos);
				return false;
			}
			const auto pa = ctx.source.pos(pos);
			ctx.R.report().warning(
				parser_strings::messages::xml_undeclared_entity,
				{ pa[0], pa[1], pa[2], { label::name, ent } });
			std::string& chunk = st[sink].chunk;
			chunk += '&';
			chunk.append(ent);
			chunk += ';';
			return true;
		}
		const size_t e = it->second;
		const entity& en = ctx.entities.entities[e];
		if (ctx.entities.active[e]) {
			const size_t depth = entity_active_depth(ctx.entities);
			fail_at(code::parse_error,
				parser_strings::messages::xml_entity_cycle, en.name,
				ctx.entities.ref_at[e], depth);
			return false;
		}
		// Replacement text with "<" is included only as parsed content.
		if (en.has_lt && !en.markup_body) {
			fail_at(code::parse_error,
				parser_strings::messages::xml_entity_markup, ent, pos);
			return false;
		}
		if (en.bad_reference) {
			fail_at(code::parse_error,
				parser_strings::messages::xml_entity_bad_reference, ent, pos);
			return false;
		}
		if (en.has_cdata_end) {
			fail_at(code::parse_error,
				parser_strings::messages::xml_cdata_end_in_text, ent, pos);
			return false;
		}
		ctx.entities.included += en.replacement.size();
		if (ctx.entities.limit != 0
				&& ctx.entities.included > ctx.entities.limit) {
			fail_at(code::out_of_range,
				parser_strings::messages::xml_entity_expansion_too_long,
				ent, pos, 0, ctx.entities.limit);
			return false;
		}
		ctx.entities.ref_at[e] = pos;
		ctx.entities.active[e] = true;
		frame f;
		f.entity = e;
		f.ref_cp = pos;
		f.owner = sink;
		if (en.markup_body) {
			flush(st[sink]);
			f.k = kind::markup;
			f.node = ctx.entities.markup_roots[e];
			f.saved_ref_cp = ctx.ref_cp;
			f.scope_frames = ctx.scope.frames.size();
			push_children(f, f.node);
			ctx.ref_cp = pos;
		} else {
			f.k = kind::text;
			f.raw = en.replacement;
		}
		st.push_back(std::move(f));
		return true;
	};
	push_pieces(p, SIZE_MAX, SIZE_MAX);
	while (!st.empty()) {
		const size_t top = st.size() - 1;
		frame& f = st[top];
		if (f.k == kind::text) {
			if (f.i >= f.raw.size()) {
				ctx.entities.active[f.entity] = false;
				st.pop_back();
				continue;
			}
			std::string& chunk = st[f.owner].chunk;
			if (f.raw[f.i] != '&') {
				append_normalized(chunk, f.raw[f.i++], white_space::text);
				continue;
			}
			const size_t semi = f.raw.find(';', f.i + 1);
			if (semi == std::string_view::npos) {
				chunk += f.raw[f.i++];
				continue;
			}
			const std::string_view ent = f.raw.substr(f.i + 1, semi - f.i - 1);
			f.i = semi + 1;
			if (!ent.empty() && ent[0] == '#') {
				const auto cp = char_ref_value(ent.substr(1));
				if (!cp) {
					fail_at(code::parse_error,
						parser_strings::messages::xml_invalid_char_ref,
						ctx.entities.entities[f.entity].name, f.ref_cp);
					return R;
				}
				chunk += to_std_string(std::u32string(1,
					static_cast<char32_t>(*cp)));
				continue;
			}
			if (!reference(ent, f.ref_cp, f.owner)) return R;
			continue;
		}
		if (f.k == kind::pieces) {
			if (f.i >= f.kids.size()) {
				flush(f);
				if (f.owner == SIZE_MAX) {
					trefs out = std::move(f.out);
					st.clear();
					return std::move(R).with_value(std::move(out));
				}
				frame& m = st[f.owner];
				if (f.out.size() == 1) m.built.emplace(f.node, f.out.front());
				else m.split.emplace(f.node, std::move(f.out));
				st.pop_back();
				continue;
			}
			const tref c = f.kids[f.i++];
			const parse_tree& ct = parse_tree::get(c);
			if (!ct.is(nt(xml_parser::nonterminal::reference))) {
				f.chunk += terminal_text(c);
				continue;
			}
			const size_t at = f.ref_cp != SIZE_MAX ? f.ref_cp : start_of(c);
			if (auto er = parse_tree::traverser(c) | nt(xml_parser::entity_ref);
					er) {
				const std::string ent = name_text(er.value());
				if (!reference(ent, at, top)) return R;
				continue;
			}
			auto cr = parse_tree::traverser(c) | nt(xml_parser::char_ref);
			if (!cr) continue;
			const std::string ref = terminal_text(cr.value());
			const size_t amp = ref.find('&');
			const size_t semi = amp == std::string::npos
				? std::string::npos : ref.find(';', amp + 1);
			std::string_view digits = amp != std::string::npos
				&& semi != std::string::npos
				? std::string_view(ref).substr(amp + 1, semi - amp - 1)
				: std::string_view{};
			if (!digits.empty() && digits[0] == '#') digits.remove_prefix(1);
			const auto cp = char_ref_value(digits);
			if (!cp) {
				fail_at(code::parse_error,
					parser_strings::messages::xml_invalid_char_ref,
					std::string_view{}, at);
				return R;
			}
			f.chunk += to_std_string(std::u32string(1,
				static_cast<char32_t>(*cp)));
			continue;
		}
		if (f.pending.empty()) {
			trefs out;
			append_content_children(f.node, out, f.built, f.split);
			ctx.entities.active[f.entity] = false;
			ctx.ref_cp = f.saved_ref_cp;
			const size_t owner = f.owner;
			st.pop_back();
			trefs& to = st[owner].out;
			to.insert(to.end(), out.begin(), out.end());
			continue;
		}
		const auto [node, up] = f.pending.back();
		f.pending.pop_back();
		if (up) {
			ctx.built = &f.built;
			ctx.split = &f.split;
			const bool ok = ctx.transform_node(node);
			ctx.built = doc_built;
			ctx.split = doc_split;
			if (!ok) {
				unwind();
				return R;
			}
			continue;
		}
		const parse_tree& pt = parse_tree::get(node);
		if (pt.is(nt(xml_parser::nonterminal::char_data))) {
			if (cdata_end_in(node)) {
				fail_at(code::parse_error,
					parser_strings::messages::xml_cdata_end_in_text,
					ctx.entities.entities[f.entity].name, f.ref_cp);
				return R;
			}
			push_pieces(node, top, f.ref_cp);
			continue;
		}
		if (pt.is(nt(xml_parser::element)) && !ctx.open_element(node)) {
			unwind();
			return R;
		}
		f.pending.push_back({ node, true });
		push_children(f, node);
	}
	return std::move(R).with_value(trefs{});
}

#endif // __IDNI__PARSER__FORMAT__XML_ENTITY_MARKUP_TMPL_H__
