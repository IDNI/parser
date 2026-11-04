// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <charconv>
#include <deque>
#include <queue>
#include "parser.h"
#include "utility/escapes.h"

namespace idni {

template <typename C, typename T>
std::ostream& operator<<(std::ostream& os, const lit<C, T>& l) {
	return os << l.to_std_string(std::basic_string<C>{});
}
template <typename C, typename T>
std::ostream& operator<<(std::ostream& os, const lits<C, T>& a) {
	size_t n = 0;
	if (a.neg) os << "~(";
	os << lookaround_op(a.la);
	for (const lit<C, T>& l : a) if (os << l; ++n != a.size()) os << " ";
	if (a.neg) os << ")";
	return os;
}
template <typename C, typename T>
std::ostream& operator<<(std::ostream& os, const conjs<C, T>& c) {
	size_t n = 0;
	if (c.size()) os << "(";
	for (const lits<C, T>& a : c)
		if (os << a; ++n != c.size()) os << " & ";
	if (c.size()) os << ")";
	return os;
}
template <typename C, typename T>
std::ostream& operator<<(std::ostream& os, const disjs<C, T>& d) {
	size_t n = 0;
	for (const conjs<C, T>& c : d)
		if (os << c; ++n != d.size()) os << " | ";
	return os;
}
template <typename C, typename T>
std::ostream& operator<<(std::ostream& os, const prods<C, T>& p) {
	for (size_t n = 0; n != p.size(); ++n)
		os << '\t' << p.at(n).first.to_std_string() << " => " <<
			p.at(n).second << '.' << std::endl;
	return os;
}
//-----------------------------------------------------------------------------
template <typename C, typename T>
nonterminals<C, T>::nonterminals(
	std::initializer_list<std::basic_string<C>> init_list)
{
	for (const auto& s : init_list)
		m.emplace(s, this->size()), this->push_back(s);
}
template <typename C, typename T>
nonterminals<C, T>::nonterminals(
	const std::vector<std::basic_string<C>>& init_list)
{
	for (const auto& s : init_list)
		m.emplace(s, this->size()), this->push_back(s);
}

template <typename C, typename T>
size_t nonterminals<C, T>::get(const std::basic_string<C>& s) {
	if (auto it = m.find(s); it != m.end()) return it->second;
	const size_t n = first_id_ + this->size();
	return m.emplace(s, n), this->push_back(s), n;
}
template <typename C, typename T>
std::optional<size_t> nonterminals<C, T>::find(
	const std::basic_string<C>& s) const {
	if (auto it = m.find(s); it != m.end()) return it->second;
	return std::nullopt;
}
template <typename C, typename T>
const std::basic_string<C>& nonterminals<C, T>::get(size_t n) const {
	assert(n >= first_id_ && n - first_id_ < this->size());
	return this->at(n - first_id_);
}
template <typename C, typename T>
lit<C, T> nonterminals<C, T>::operator()(const std::basic_string<C>& s) {
	return (*this)(get(s));
}
template <typename C, typename T>
lit<C, T> nonterminals<C, T>::operator()(size_t n) {
	return lit<C, T>{ n, &*this };
}
//-----------------------------------------------------------------------------
template <typename C, typename T>
lit<C, T>::lit() : data(static_cast<T>(0)), is_null_(true) { }
template <typename C, typename T>
lit<C, T>::lit(T c) : data(c), nts(0) { }
template <typename C, typename T>
lit<C, T>::lit(size_t n, const nonterminals<C, T>* nts) : data(n), nts(nts) { }
template <typename C, typename T>
bool lit<C, T>::nt() const { return std::holds_alternative<size_t>(data); }
template <typename C, typename T>
size_t lit<C, T>::n() const { return std::get<size_t>(data); }
template <typename C, typename T>
T lit<C, T>::t() const { return std::get<T>(data); }
template <typename C, typename T>
bool lit<C, T>::is_null() const { return is_null_; }
template <typename C, typename T>
std::vector<T> lit<C, T>::to_terminals() const {
	if (nt() || is_null()) return {};
	return { t() };
}
template <typename C, typename T>
std::basic_string<C> lit<C, T>::to_string(const std::basic_string<C>& nll)const{
	if (nt()) return nts->get(n());
	else if (is_null()) return nll;
	else if constexpr (std::is_same_v<T, bool>)
		return from_cstr<C>(t() ? "1" : "0");
	else if constexpr (std::is_same_v<C,char> && std::is_same_v<C, T>) {
		// byte terminal: escape in the byte domain
		std::string body = idni::escapes::encode(
			std::string(1, t()), idni::escapes::tgf_char);
		return from_str<C>("'" + body + "'");
	} else if constexpr ((std::is_same_v<C,char32_t> &&
						std::is_same_v<C, T>) ||
		(std::is_same_v<C,char> && std::is_same_v<T,char32_t>))
	{
		// codepoint terminal: escape in the codepoint domain
		std::string body = idni::escapes::encode(
			std::u32string(1, (char32_t)t()), idni::escapes::tgf_char);
		return from_str<C>("'" + body + "'");
	}
	return nll;
}
template <typename C, typename T>
std::string lit<C, T>::to_std_string(const std::basic_string<C>& nll) const {
	return idni::to_std_string(this->to_string(nll));
}
template <typename C, typename T>
auto lit<C, T>::operator<=>(const lit<C, T>& l) const {
	if (nt() != l.nt()) return nt() <=> l.nt();
	if (nt()) return n() == l.n() ? nts <=> l.nts : n() <=> l.n();
	// null holds T(0), so it sorts next to the terminal 0 and stays apart
	if (t() != l.t()) return t() <=> l.t();
	return l.is_null() <=> is_null();
}
template <typename C, typename T>
bool lit<C, T>::operator==(const lit<C, T>& l) const {
	if (nt() != l.nt()) return false;
	if (nt()) return n() == l.n() && nts == l.nts;
	if (is_null() != l.is_null()) return is_null() == l.is_null();
	else return t() == l.t();
}
//-----------------------------------------------------------------------------
template <typename C, typename T>
lits<C, T> operator+(const lit<C, T>& x, const lit<C, T>& y) {
	return lits<C, T>({ x, y });
}
template <typename C, typename T>
lits<C, T> operator+(const lits<C, T>& x, const lit<C, T>& l) {
	lits<C, T> a(x);
	if (x.neg && !x.empty()) a.neg_in_sequence = true;
	return a.push_back(l), a;
}
// The sum keeps only the flags of x, so a negated operand is marked. A
// lookahead of y stays on the sum, which find_lookaheads() then rejects.
template <typename C, typename T>
lits<C, T> operator+(const lits<C, T>& x, const lits<C, T>& y) {
	lits<C, T> a(x);
	if (y.neg_in_sequence || (y.neg && !x.empty())
		|| (x.neg && !x.empty() && !y.empty()))
			a.neg_in_sequence = true;
	if (a.la == lookahead::none) a.la = y.la;
	for (const lit<C, T>& l : y) a.push_back(l);
	return a;
}
template <typename C, typename T>
lits<C, T> operator~(const lits<C, T>& x) {
	lits<C, T> r(x);
	return r.neg = !x.neg, r;
}
//-----------------------------------------------------------------------------
template <typename C, typename T>
bool operator<=(const conjs<C, T>& x, const conjs<C, T>& y) {
	for (const lits<C, T>& a : x) if (y.find(a) == y.end()) return false;
	return true;
}
template <typename C, typename T>
conjs<C, T> simplify(const conjs<C, T>& c) {
	for (lits<C, T> na : c) {
		na.neg = !na.neg;
		if (c.contains(na)) return {};
	}
	return c;
}
// one past the largest conjunct place of c
template <typename C, typename T>
size_t conjs_end(const conjs<C, T>& c) {
	size_t e = 0;
	for (const lits<C, T>& a : c) e = std::max(e, a.ord + 1);
	return e;
}
template <typename C, typename T>
conjs<C, T> operator&(const conjs<C, T>& x, const conjs<C, T>& y) {
	conjs<C, T> r = x;
	const size_t base = conjs_end(x);
	for (lits<C, T> b : y) b.ord += base, r.insert(std::move(b));
	return simplify<C, T>(r);
}
// x must have no contradiction, as each result of simplify(), because only
// the conjuncts of y are checked: a join then copies no set and checks no pair
template <typename C, typename T>
conjs<C, T>& operator&=(conjs<C, T>& x, const conjs<C, T>& y) {
	if (&x == &y) return x = x & y;
	const size_t base = conjs_end(x);
	for (lits<C, T> b : y) b.ord += base, x.insert(std::move(b));
	for (lits<C, T> nb : y) {
		nb.neg = !nb.neg;
		if (x.contains(nb)) return x.clear(), x;
	}
	return x;
}
template <typename C, typename T>
conjs<C, T> operator+(const conjs<C, T>& x, const conjs<C, T>& y) {
	conjs<C, T> r;
	const size_t n = conjs_end(y);
	for (const lits<C, T>& a : x)
		for (const lits<C, T>& b : y) {
			lits<C, T> ab = a + b;
			ab.ord = a.ord * n + b.ord;
			r.insert(std::move(ab));
		}
	return simplify<C, T>(r);
}
//-----------------------------------------------------------------------------
template <typename C, typename T>
disjs<C, T>& top(prods<C, T>& p) { return p.back().second; }
template <typename C, typename T>
const disjs<C, T>& top(const prods<C, T>& p) { return p.back().second; }
template <typename C, typename T>
disjs<C, T> simplify(const disjs<C, T>& x) {
	disjs<C, T> y, z;
	for (conjs<C, T> c : x)
		if (!(c = simplify(c)).empty()) y.insert(c);
	for (conjs<C, T> c : y) {
		bool f = false;
		for (conjs<C, T> d : y)
			if (c != d && c <= d) { f = true; break; }
		if (!f) z.insert(c);
	}
	return z;
}
template <typename C, typename T>
disjs<C, T> operator|(const disjs<C, T>& x, const disjs<C, T>& y) {
	disjs<C, T> r;
	return r.insert(x.begin(), x.end()), r.insert(y.begin(), y.end()), r;
}
template <typename C, typename T>
disjs<C, T> operator&(const disjs<C, T>& x, const conjs<C, T>& y) {
	disjs<C, T> r;
	for (const conjs<C, T>& c : x) r.insert(c & y);
	return r;
}
template <typename C, typename T>
disjs<C, T> operator&(const disjs<C, T>& x, const disjs<C, T>& y) {
	disjs<C, T> r;
	for (const conjs<C, T>& c : x)
		for (const conjs<C, T>& d : y) r.insert(c & d);
	return simplify<C, T>(r);
}
// a join of single conjunctions changes the one conjunction of x in place,
// so that conjunction has the precondition of conjs &=
template <typename C, typename T>
disjs<C, T>& operator&=(disjs<C, T>& x, const disjs<C, T>& y) {
	if (&x == &y || x.size() != 1 || y.size() != 1) return x = x & y;
	auto c = x.extract(x.begin());
	c.value() &= *y.begin();
	if (!c.value().empty()) x.insert(std::move(c));
	return x;
}
template <typename C, typename T>
disjs<C, T> operator+(const disjs<C, T>& x, const conjs<C, T>& y) {
	disjs<C, T> r;
	for (const conjs<C, T>& c : x) r.insert(c + y);
	return r;
}
template <typename C, typename T>
disjs<C, T> operator+(const disjs<C, T>& x, const disjs<C, T>& y) {
	disjs<C, T> r;
	for (const conjs<C, T>& c : x)
		for (const conjs<C, T>& d : y) r.insert(c + d);
	return r;
}
template <typename C, typename T>
disjs<C, T> operator~(const conjs<C, T>& x) {
	disjs<C, T> r;
	for (const lits<C, T>& a : x) r.insert(conjs<C, T>{ ~a });
	//cout << "\nnegating conjs: " << x << " to: " << r << std::endl;
	return r;
}
template <typename C, typename T>
disjs<C, T> operator~(const disjs<C, T>& x) {
	std::set<disjs<C, T>> ncs; // negated conjunctions = disjunctions
	for (const conjs<C, T>& c : x) ncs.insert(~c);
	if (ncs.size() == 0) return {}; // empty, return empty disjs
	if (ncs.size() == 1) return *(ncs.begin()); // return first if only one
	// otherwise do combinations
	std::vector<conjs<C, T>> rcs; // disjuncted conjss to return
	std::vector<disjs<C, T>> ncsv(ncs.begin(), ncs.end()); // negated conjunctions vector = vector of disjunctions
	std::vector<conjs<C, T>> cs(ncsv[0].begin(), ncsv[0].end());
	//cout << "cs("<<cs.size()<<"): " << disjs(cs.begin(), cs.end()) << std::endl;
	for (size_t i = 1; i != ncsv.size(); ++i) {
		std::vector<conjs<C, T>> next(ncsv[i].begin(), ncsv[i].end());
		//cout << "\tncs("<<next.size()<<"): " << disjs(next.begin(), next.end()) << std::endl;
		for (size_t j = 0; j != next.size(); ++j)
			for (size_t k = 0; k != cs.size(); ++k) {
				conjs<C, T> c(cs[k]);
				c.insert(*(next[j].begin()));
				rcs.push_back(c);
			}
		cs = rcs;
		//cout << "cs*("<<cs.size()<<"): " << disjs(cs.begin(), cs.end()) << std::endl;
	}
	disjs<C, T> r(cs.begin(), cs.end());
	//cout << "\nnegating disjs d: " << x << " to: `" << r << "`" << std::endl;
	return simplify<C, T>(r); // is simplify needed here?
}

//-----------------------------------------------------------------------------

template <typename C, typename T>
bool prod<C, T>::operator==(const prod<C, T>& p) const  {
	return first == p.first && second == p.second
		&& guard == p.guard;
}

//-----------------------------------------------------------------------------
template <typename C, typename T>
void simplify(prods<C, T>& p) {
	for (auto& x : p) x.second = simplify<C, T>(x.second);
}
template <typename C, typename T>
prods<C, T> operator|(const prods<C, T>& x, const prods<C, T>& y) {
	//assert(!x.empty() && !y.empty());
	if (x.empty()) return y;
	if (y.empty()) return x;
	prods<C, T> r;
	for (size_t n = 0; n != x.size() - 1; ++n) r.push_back(x[n]);
	for (size_t n = 0; n != y.size() - 1; ++n) r.push_back(y[n]);
	r.emplace_back(lit<C, T>{}, top<C, T>(x) | top<C, T>(y));
	return r;
}
template <typename C, typename T>
prods<C, T> operator|(const prods<C, T>& x, const C& c) {
	//assert(!x.empty());
	if (x.empty()) return prods<C, T>{ c };
	return x | prods<C, T>{ c };
}
template <typename C, typename T>
prods<C, T> operator|(const prods<C, T>& x, const C* s) {
	if (x.empty()) return prods<C, T>{ std::basic_string<C>(s) };
	return x | std::basic_string<C>(s);
}
template <typename C, typename T>
prods<C, T> operator|(const prods<C, T>& x,const std::basic_string<C>& s){
	//assert(!x.empty());
	if (x.empty()) return prods<C, T>(s);
	return x | prods<C, T>(s);
}
template <typename C, typename T>
prods<C, T> operator&(const prods<C, T>& x, const prods<C, T>& y) {
	//assert(!x.empty() && !y.empty());
	if (x.empty()) return y;
	if (y.empty()) return x;
	prods<C, T> r;
	for (size_t n = 0; n != x.size() - 1; ++n) r.push_back(x[n]);
	for (size_t n = 0; n != y.size() - 1; ++n) r.push_back(y[n]);
	return r.emplace_back(lit<C, T>{}, top<C, T>(x) & top<C, T>(y)), r;
}
template <typename C, typename T>
prods<C, T>& operator&=(prods<C, T>& x, const prods<C, T>& y) {
	if (&x == &y) return x = x & y;
	if (x.empty()) return x = y;
	if (y.empty()) return x;
	disjs<C, T> d = std::move(top<C, T>(x));
	x.pop_back();
	for (size_t n = 0; n != y.size() - 1; ++n) x.push_back(y[n]);
	d &= top<C, T>(y);
	return x.emplace_back(lit<C, T>{}, std::move(d)), x;
}

template <typename C, typename T>
prods<C, T> operator&(const prods<C, T>& x, const C& c) {
	//assert(!x.empty());
	if (x.empty()) return prods<C, T>{ c };
	return x & prods<C, T>{ c };
}
template <typename C, typename T>
prods<C, T> operator&(const prods<C, T>& x, const C* s) {
	if (x.empty()) return prods<C, T>{ std::basic_string<C>(s) };
	return x & std::basic_string<C>(s);
}
template <typename C, typename T>
prods<C, T> operator&(const prods<C, T>& x,const std::basic_string<C>& s){
	//assert(!x.empty());
	if (x.empty()) return prods<C, T>(s);
	return x & prods<C, T>(s);
}
template <typename C, typename T>
prods<C, T> operator+(const prods<C, T>& x, const prods<C, T>& y) {
	if (x.empty()) return y;
	if (y.empty()) return x;
	prods<C, T> r;
	for (size_t n = 0; n != x.size() - 1; ++n) r.push_back(x[n]);
	for (size_t n = 0; n != y.size() - 1; ++n) r.push_back(y[n]);
	r.emplace_back(lit<C, T>{}, top<C, T>(x) + top<C, T>(y));
	return r;
}
template <typename C, typename T>
prods<C, T> operator+(const prods<C, T>& x, const T& c) {
	if (x.empty()) return prods<C, T>{ c };
	return x + prods<C, T>{ c };
}
template <typename C, typename T>
prods<C, T> operator+(const prods<C, T>& x, const T* s) {
	if (x.empty()) return prods<C, T>{ std::basic_string<C>(s) };
	return x + std::basic_string<C>(s);
}
template <typename C, typename T>
prods<C, T> operator+(const prods<C, T>& x,const std::basic_string<C>& s){
	//assert(!x.empty());
	prods<C, T> r(x);
	for (const auto& c : s) r = r + c;
	return r;
}
template <typename C, typename T>
prods<C, T> operator~(const prods<C, T>& x) {
	prods<C, T> r = x;
	top<C, T>(r) = ~top<C, T>(r);
	// cout << "\nnegating prods: " << x << " to: " << r << std::endl;
	return r;
}
// a lookahead conjunct holds one literal, the grammar checks the shape
template <typename C, typename T>
prods<C, T> with_lookahead(const prods<C, T>& x, lookahead k) {
	prods<C, T> r = x;
	disjs<C, T> d;
	for (const conjs<C, T>& c : top<C, T>(r)) {
		conjs<C, T> nc;
		for (lits<C, T> a : c) a.la = k, nc.insert(std::move(a));
		d.insert(std::move(nc));
	}
	top<C, T>(r) = std::move(d);
	return r;
}
template <typename C, typename T>
prods<C, T> ahead(const prods<C, T>& x) {
	return with_lookahead(x, lookahead::ahead);
}
template <typename C, typename T>
prods<C, T> not_ahead(const prods<C, T>& x) {
	return with_lookahead(x, lookahead::not_ahead);
}
template <typename C, typename T>
prods<C, T> behind(const prods<C, T>& x) {
	return with_lookahead(x, lookahead::behind);
}
template <typename C, typename T>
prods<C, T> not_behind(const prods<C, T>& x) {
	return with_lookahead(x, lookahead::not_behind);
}
template <typename C, typename T>
prods<C, T> prods_from_table(const prod_table& t, const std::vector<T>& ts,
	nonterminals<C, T>& ns, idni::diagnostics::report* diag)
{
	using idni::diagnostics::code;
	using idni::parser_strings::label;
	using idni::parser_strings::messages;
	// a part of a broken table is a wrong grammar, so it gives nothing
	auto fail = [diag](code c, std::string_view msg, size_t cell) {
		if (diag) diag->error(c, msg, {{ label::index, cell }});
		else std::cerr << msg << ": cell " << cell << '\n';
		return prods<C, T>{};
	};
	const size_t first_nt = ns.first_id(), end_nt = first_nt + ns.size();
	auto known_nt = [&](size_t i) { return i >= first_nt && i < end_nt; };
	const std::uint32_t* const c = t.cells;
	prods<C, T> p, nul(lit<C, T>{});
	size_t at = 0;
	while (at != t.size) {
		if (t.size - at < 3) return fail(code::out_of_range,
			messages::prod_table_end, t.size);
		const std::uint32_t head = c[at], guard = c[at + 1],
			conjuncts = c[at + 2];
		if (!known_nt(head)) return fail(code::out_of_range,
			messages::prod_table_nonterminal, at);
		if (guard > t.guards_size) return fail(code::out_of_range,
			messages::prod_table_guard, at + 1);
		if (conjuncts == 0) return fail(code::invalid_argument,
			messages::prod_table_no_conjunct, at + 2);
		at += 3;
		prods<C, T> body;
		for (std::uint32_t k = 0; k != conjuncts; ++k) {
			if (t.size - at < 2) return fail(code::out_of_range,
				messages::prod_table_end, t.size);
			const std::uint32_t kind = c[at], size = c[at + 1];
			if ((kind >> 1) > static_cast<std::uint32_t>(
				lookahead::not_behind)) return fail(
					code::invalid_argument,
					messages::prod_table_lookahead, at);
			if (size == 0) return fail(code::invalid_argument,
				messages::prod_table_empty_conjunct, at + 1);
			at += 2;
			if (t.size - at < size) return fail(code::out_of_range,
				messages::prod_table_end, t.size);
			prods<C, T> e;
			for (const size_t last = at + size; at != last; ++at) {
				const std::uint32_t i = c[at] >> prod_table_kind_bits;
				switch (c[at] & prod_table_kind_mask) {
				case prod_table_nonterminal:
					if (!known_nt(i)) return fail(code::out_of_range,
						messages::prod_table_nonterminal, at);
					e = e + prods<C, T>{ ns(i) };
					break;
				case prod_table_terminal:
					if (i >= ts.size()) return fail(
						code::out_of_range,
						messages::prod_table_terminal, at);
					e = e + prods<C, T>{ ts[i] };
					break;
				case prod_table_null:
					if (i != 0) return fail(code::invalid_argument,
						messages::prod_table_null, at);
					e = e + nul;
					break;
				default: return fail(code::invalid_argument,
					messages::prod_table_literal, at);
				}
			}
			const auto la = static_cast<lookahead>(kind >> 1);
			if (la != lookahead::none) e = with_lookahead(e, la);
			if (kind & 1) e = ~e;
			body = body & e;
		}
		p(prods<C, T>{ ns(head) }, body);
		if (guard) p.back().guard = t.guards[guard - 1];
	}
	return p;
}
template <typename C, typename T>
prods<C, T>::prods() : prods_t() { }
template <typename C, typename T>
prods<C, T>::prods(const lit<C, T>& l) : prods_t() { (*this)(l); }
template <typename C, typename T>
prods<C, T>::prods(T t) : prods(lit<C, T>(t)) { }
template <typename C, typename T>
prods<C, T>::prods(const C* s) requires std::same_as<T, bool>
	: prods(std::basic_string<C>(s)) { }
template <typename C, typename T>
prods<C, T>::prods(const std::basic_string<C>& s) : prods_t() { (*this)(s); }
template <typename C, typename T>
prods<C, T>::prods(const std::vector<T>& v) : prods_t() { (*this)(v); }
template <typename C, typename T>
void prods<C, T>::operator()(const lit<C, T>& l) {
	this->emplace_back(lit<C, T>{},
		disjs<C, T>{ conjs<C, T>{ lits<C, T>({ l }) } });
}
template <typename C, typename T>
void prods<C, T>::operator()(const std::basic_string<C>& s) {
	lits<C, T> a;
	for (const C& c : s) a.emplace_back(c);
	this->emplace_back(lit<C, T>{},
		disjs<C, T>{ conjs<C, T>{ a } });
}
template <typename C, typename T>
void prods<C, T>::operator()(const std::vector<T>& s) {
	lits<C, T> a;
	for (const T& t : s) a.emplace_back(t);
	this->emplace_back(lit<C, T>{},
		disjs<C, T>{ conjs<C, T>{ a } });
}
template <typename C, typename T>
void prods<C, T>::operator()(const prods<C, T>& l, const prods<C, T>& p) {
	(*this)(l.to_lit(), p);
	if (l.back().guard) this->back().guard = l.back().guard;
}
template <typename C, typename T>
void prods<C, T>::operator()(const lit<C, T>& l, const prods<C, T>& p) {
	assert(p.size());
	this->emplace_back(l, p.to_disjs());
}
template <typename C, typename T>
bool prods<C, T>::operator==(const lit<C, T>& l) const { return l == to_lit(); }
template <typename C, typename T>
lit<C, T> prods<C, T>::to_lit() const {
	if (!(this->size() && this->back().second.size() &&
		this->back().second.begin()->size() &&
		this->back().second.begin()->begin()->size()))
			return lit<C, T>{};
	return this->back().second.begin()->begin()->back();
}
template <typename C, typename T>
disjs<C, T> prods<C, T>::to_disjs() const {
	assert(this->size());
	return this->back().second;
}
template <typename C, typename T>
bool operator==(const lit<C, T>& l, const prods<C, T>& p) {
	return p == l;
}
//-----------------------------------------------------------------------------
template <typename T>
void char_class_fns<T>::operator()(size_t nt, const char_class_fn<T>& fn) {
	this->fns.emplace(nt, fn);
	this->ps.emplace(nt, std::map<T, size_t>{});
}
template <typename T>
void char_class_fns<T>::range(size_t nt, T lo, T hi) {
	// a signed char above 0x7F is negative, so the compare is unsigned
	(*this)(nt, [lo, hi](T c) {
		const char32_t v = detail::code_point_of(c);
		return detail::code_point_of(lo) <= v
			&& v <= detail::code_point_of(hi);
	});
	ranges.emplace(nt, std::pair<T, T>{ lo, hi });
}
template <typename T>
bool char_class_fns<T>::is_fn(size_t nt) const {
	return fns.find(nt) != fns.end();
}
template <typename T>
bool char_class_fns<T>::is_range(size_t nt) const {
	return ranges.find(nt) != ranges.end();
}
template <typename T>
void char_class_fns<T>::above(size_t nt, std::vector<std::pair<T, T>> r) {
	above_ranges[nt] = std::move(r);
}
template <typename T>
bool char_class_fns<T>::is_open_above(size_t nt) const {
	if constexpr (!terminal_traits<T>::has_invalid_value) return false;
	// the grammar reads a derived or a lookahead class from its rules
	return is_fn(nt) && !is_derived(nt) && !is_lookahead_fn(nt)
		&& !is_range(nt) && nt != eof_fn && !above_ranges.contains(nt);
}
template <typename T>
bool char_class_fns<T>::is_derived(size_t nt) const {
	return derived.find(nt) != derived.end();
}
template <typename T>
bool char_class_fns<T>::is_eof_fn(size_t nt) const {
	return nt == eof_fn;
}
template <typename T>
bool char_class_fns<T>::is_lookahead_fn(size_t nt) const {
	return lookaheads.find(nt) != lookaheads.end();
}

template <typename C, typename T>
char_class_fns<T> predefined_char_classes(
	const std::vector<std::string>& cc_fn_names,
	const std::map<std::string, std::string>& renames,
	nonterminals<C, T>& nts, idni::diagnostics::report* diag)
{
	using namespace idni::parser_strings;
	char_class_fns<T> r;
	if constexpr (!std::is_same_v<T, char> && !std::is_same_v<T, char32_t>)
		return r;
	namespace cl = charclasses;
	namespace uc = charclasses::unicode;
	using form = cl::range_form;
	struct predef_class {
		char_class_fn<T> fn;
		cl::code_ranges (*ranges)(char32_t);
	};
	std::map<std::string, predef_class> predef{
		{ "eof",       { cl::iseof<T>, nullptr } },
		{ "any",       { cl::isany<T>,
			cl::class_ranges_of<T, cl::isany<T>, form::any> } },
		{ "ascii",     { cl::isascii<T>,
			cl::class_ranges_of<T, cl::isascii<T>, form::ascii> } },
		{ "alnum",     { cl::isalnum<T>,
			cl::class_ranges_of<T, cl::isalnum<T>, form::ascii_table> } },
		{ "alpha",     { cl::isalpha<T>,
			cl::class_ranges_of<T, cl::isalpha<T>, form::ascii_table> } },
		{ "blank",     { cl::isblank<T>,
			cl::class_ranges_of<T, cl::isblank<T>, form::ascii_table> } },
		{ "cntrl",     { cl::iscntrl<T>,
			cl::class_ranges_of<T, cl::iscntrl<T>, form::ascii_table> } },
		{ "digit",     { cl::isdigit<T>,
			cl::class_ranges_of<T, cl::isdigit<T>, form::ascii_table> } },
		{ "graph",     { cl::isgraph<T>,
			cl::class_ranges_of<T, cl::isgraph<T>, form::ascii_table> } },
		{ "lower",     { cl::islower<T>,
			cl::class_ranges_of<T, cl::islower<T>, form::ascii_table> } },
		{ "printable", { cl::isprint<T>,
			cl::class_ranges_of<T, cl::isprint<T>, form::ascii_table> } },
		{ "punct",     { cl::ispunct<T>,
			cl::class_ranges_of<T, cl::ispunct<T>, form::ascii_table> } },
		{ "space",     { cl::isspace<T>,
			cl::class_ranges_of<T, cl::isspace<T>, form::ascii_table> } },
		{ "upper",     { cl::isupper<T>,
			cl::class_ranges_of<T, cl::isupper<T>, form::ascii_table> } },
		{ "xdigit",    { cl::isxdigit<T>,
			cl::class_ranges_of<T, cl::isxdigit<T>, form::ascii_table> } },
		{ "unicode_alnum",     { uc::isalnum<T>,
			cl::class_ranges_of<T, uc::isalnum<T>, form::unicode_table> } },
		{ "unicode_alpha",     { uc::isalpha<T>,
			cl::class_ranges_of<T, uc::isalpha<T>, form::unicode_table> } },
		{ "unicode_blank",     { uc::isblank<T>,
			cl::class_ranges_of<T, uc::isblank<T>, form::unicode_table> } },
		{ "unicode_cntrl",     { uc::iscntrl<T>,
			cl::class_ranges_of<T, uc::iscntrl<T>, form::unicode_table> } },
		{ "unicode_digit",     { uc::isdigit<T>,
			cl::class_ranges_of<T, uc::isdigit<T>, form::unicode_table> } },
		{ "unicode_graph",     { uc::isgraph<T>,
			cl::class_ranges_of<T, uc::isgraph<T>, form::unicode_table> } },
		{ "unicode_lower",     { uc::islower<T>,
			cl::class_ranges_of<T, uc::islower<T>, form::unicode_table> } },
		{ "unicode_printable", { uc::isprint<T>,
			cl::class_ranges_of<T, uc::isprint<T>, form::unicode_table> } },
		{ "unicode_punct",     { uc::ispunct<T>,
			cl::class_ranges_of<T, uc::ispunct<T>, form::unicode_table> } },
		{ "unicode_space",     { uc::isspace<T>,
			cl::class_ranges_of<T, uc::isspace<T>, form::unicode_table> } },
		{ "unicode_upper",     { uc::isupper<T>,
			cl::class_ranges_of<T, uc::isupper<T>, form::unicode_table> } },
		{ "unicode_xdigit",    { uc::isxdigit<T>,
			cl::class_ranges_of<T, uc::isxdigit<T>, form::unicode_table> } },
		{ "unicode_xid_start", { uc::isxid_start<T>,
			cl::class_ranges_of<T, uc::isxid_start<T>,
				form::property_table> } },
		{ "unicode_xid_continue", { uc::isxid_continue<T>,
			cl::class_ranges_of<T, uc::isxid_continue<T>,
				form::property_table> } }
	};
	r(nts.get(std::basic_string<C>{}), [](T) { return false; });
	r.above(nts.get(std::basic_string<C>{}), {});
	auto new_name = [&renames](const std::string& cc) {
		auto it = renames.find(cc);
		return it == renames.end() ? cc : it->second;
	};
	// the source class and the name of each class to load, in the order
	// of cc_fn_names, so that a grammar without renames keeps its ids
	std::vector<std::pair<std::string, std::string>> loads;
	std::set<std::string> listed;
	for (const auto& cc : cc_fn_names) {
		listed.insert(cc);
		loads.emplace_back(cc, new_name(cc));
	}
	for (const auto& [cc, name] : renames)
		if (!listed.count(cc)) loads.emplace_back(cc, name);
	std::map<std::string, size_t> uses;
	for (const auto& [cc, name] : loads) ++uses[name];
	auto error = [&diag](idni::diagnostics::code c, std::string_view msg,
		const std::string& name)
	{
		if (diag) diag->error(c, msg, {{ label::name, name }});
		else std::cerr << msg << ": " << to_string(name) << '\n';
	};
	for (const auto& [name, n] : uses)
		if (n > 1) error(idni::diagnostics::code::invalid_argument,
			messages::char_class_name_twice, name);
	for (const auto& [cc, name] : loads) {
		if (uses[name] > 1) continue;
		auto it = predef.find(cc);
		if (it == predef.end()) {
			// a name used twice has its error already
			if (auto u = uses.find(cc); u == uses.end() || u->second < 2)
				error(idni::diagnostics::code::unknown_char_class,
					messages::unknown_char_class, cc);
			continue;
		}
		auto nt = nts.get(from_str<C>(name));
		r(nt, it->second.fn);
		r.above(nt, {});
		if constexpr (terminal_traits<T>::has_invalid_value)
			if (cc == "any") r.above(nt, { { static_cast<T>(
				char_class_range_limit<T>() + 1), static_cast<T>(
				terminal_traits<T>::invalid_value() - 1) } });
		if (it->second.ranges) r.range_forms[nt] = it->second.ranges;
		if (name != cc) r.renamed[nt] = cc;
		if (cc == "eof") r.eof_fn = nt;
	}
	return r;
}

template <typename C, typename T>
char_class_fns<T> predefined_char_classes(
	const std::vector<std::string>& cc_fn_names, nonterminals<C, T>& nts,
	idni::diagnostics::report* diag)
{
	return predefined_char_classes<C, T>(cc_fn_names, {}, nts, diag);
}

template <typename C, typename T>
idni::diagnostics::result<size_t> add_char_class_range(
	[[maybe_unused]] char_class_fns<T>& cc,
	[[maybe_unused]] nonterminals<C, T>& nts,
	[[maybe_unused]] char32_t lo, [[maybe_unused]] char32_t hi,
	[[maybe_unused]] const std::string& name)
{
	using namespace idni::parser_strings;
	idni::diagnostics::result<size_t> r;
	if constexpr (!std::is_same_v<T, char> && !std::is_same_v<T, char32_t>)
		return r.with_error(idni::diagnostics::code::unsupported_operation,
			messages::char_class_range_terminal);
	else {
		const char32_t limit = char_class_range_limit<T>();
		const bool bytes = detail::is_byte_range<T>(lo, hi);
		const std::string from = detail::range_end_text(lo, bytes);
		const std::string to = detail::range_end_text(hi, bytes);
		if (lo > hi) return r.with_error(
			idni::diagnostics::code::invalid_argument,
			messages::char_class_range_reversed,
			{ { label::from, from }, { label::to, to } });
		if (hi > limit) return r.with_error(
			idni::diagnostics::code::out_of_range,
			messages::char_class_range_too_high,
			{ { label::to, to },
			{ label::limit, detail::range_end_text(limit, bytes) } });
		// the TGF path refuses a surrogate end, so this path does too
		auto surrogate = [](char32_t c) {
			return c >= 0xD800 && c <= 0xDFFF;
		};
		if (surrogate(lo) || surrogate(hi)) return r.with_error(
			idni::diagnostics::code::invalid_argument,
			messages::char_class_range_end,
			{ { label::from, from }, { label::to, to } });
		// `__E_range_0061_007A` from U+ ends, `__E_range_x80_xBF` from 0x ends
		const size_t cut = bytes ? 1 : 2;
		std::string n = name.empty()
			? "__E_range_" + from.substr(cut) + "_" + to.substr(cut) : name;
		size_t nt = nts.get(from_str<C>(n));
		// one name, one class: the same range twice is the same class
		if (auto it = cc.ranges.find(nt); it != cc.ranges.end()
			&& it->second == std::pair<T, T>{ static_cast<T>(lo),
				static_cast<T>(hi) })
					return r.with_value(nt);
		if (cc.is_fn(nt)) return r.with_error(
			idni::diagnostics::code::invalid_argument,
			messages::char_class_name_twice, { { label::name, n } });
		cc.range(nt, static_cast<T>(lo), static_cast<T>(hi));
		return r.with_value(nt);
	}
}
//-----------------------------------------------------------------------------
template <typename C, typename T>
std::shared_ptr<nonterminals<C, T>> grammar<C, T>::table_or_new(
	std::shared_ptr<nonterminals<C, T>> nts_)
{
	if (nts_) return nts_;
	return std::make_shared<nonterminals<C, T>>();
}
template <typename C, typename T>
grammar<C, T>::grammar(nonterminals<C, T>& nts_,
	options opt)
	: grammar(std::shared_ptr<nonterminals<C, T>>(
		std::shared_ptr<void>(), &nts_), opt) { }
template <typename C, typename T>
grammar<C, T>::grammar(std::shared_ptr<nonterminals<C, T>> nts_,
	options opt)
	: opt_(opt), nts_handle_(table_or_new(std::move(nts_))),
	  nts(*nts_handle_), start(nts.get(from_cstr<C>("start")), &nts)
{
	// a parse only reads the table, so the ambiguity node is in it first
	nts.get(from_cstr<C>("__AMB__"));
}
template <typename C, typename T>
grammar<C, T>::grammar(nonterminals<C, T>& nts_, const prods<C, T>& ps,
	const prods<C, T>& start, const char_class_fns<T>& cc_fns,
	options opt, idni::diagnostics::report* diag)
	: grammar(std::shared_ptr<nonterminals<C, T>>(
		std::shared_ptr<void>(), &nts_), ps, start, cc_fns, opt, diag) { }
template <typename C, typename T>
grammar<C, T>::grammar(std::shared_ptr<nonterminals<C, T>> nts_,
	const prods<C, T>& ps, const prods<C, T>& start,
	const char_class_fns<T>& cc_fns, options opt,
	idni::diagnostics::report* diag)
	: opt_(opt), nts_handle_(table_or_new(std::move(nts_))),
	  nts(*nts_handle_), start(start.to_lit()), cc_fns(cc_fns)
{
	// a caller may pass a container another grammar already used
	for (size_t nt : this->cc_fns.derived)
		this->cc_fns.fns.erase(nt);
	for (const auto& [nt, k] : this->cc_fns.lookaheads)
		this->cc_fns.fns.erase(nt);
	this->cc_fns.derived.clear(), this->cc_fns.ps.clear();
	this->cc_fns.lookaheads.clear();
	if (diag) check_above_ranges(*diag);
	size_t neg_id = 0;
	// load prods
	// every disjunction has its own prod rule
	for (const prod<C, T>& p : ps) for (const conjs<C, T>& c : p.second) {
		std::vector<lits<C, T>> new_conjs;
		for (const lits<C, T>& l : c)
			if (opt_.transform_negation && l.neg
				&& l.la == lookahead::none)
		{
			// create a negative rule for a negative conjunction
			auto l_nt = nts(from_cstr<C>("__N_")
				+ from_str<C>(std::to_string(neg_id++)));
			lits<C, T> ot(l), nt({ l_nt });
			nt.neg = true, ot.neg = false, nt.ord = l.ord;
			G.emplace_back(l_nt, std::vector<lits<C, T>>{{ ot }});
			negation_prods_.insert(G.size() - 1);
			new_conjs.push_back(nt);
		} else new_conjs.push_back(l);
		// stable_sort takes a nothrow buffer and hides its allocation failure.
		// The conjuncts of one rule are few, so an insertion sort fits.
		for (auto it = new_conjs.begin(); it != new_conjs.end(); ++it)
			std::rotate(std::upper_bound(new_conjs.begin(), it, *it,
				[](const lits<C, T>& a, const lits<C, T>& b) {
					return a.ord < b.ord;
				}), it, std::next(it));
		G.emplace_back(p.first, new_conjs);
		if (c.size() > 1) conjunctives.insert(G.size()-1);
		if (p.guard) {
			//DBG(std::cout << "\tguard: " << p.guard.value() << "\n";)
			size_t gid = guards.size();
			for (size_t i = 0; i < guards.size(); ++i)
				if (guards[i] == p.guard.value()) {
					gid = i;
					break;
				}
			if (gid == guards.size())
				guards.push_back(p.guard.value());
			grdm[G.size()-1] = gid;
		}
	}
	// a parse only reads the table, so the ambiguity node is in it first
	nts.get(from_cstr<C>("__AMB__"));
	runtime_base_ = G.size();
	if (diag) for (const prod<C, T>& p : ps) {
		bool in_sequence = false;
		for (const conjs<C, T>& c : p.second)
			for (const lits<C, T>& l : c)
				in_sequence = in_sequence || l.neg_in_sequence;
		if (in_sequence) diag->error(
			idni::diagnostics::code::invalid_argument,
			idni::parser_strings::messages::negation_in_sequence,
			{{ idni::parser_strings::label::name,
				p.first.to_std_string() }});
	}
	// A production id is 32-bit and a conjunct or literal index is 16-bit.
	// The prods API builds sets, so reject here before the chart sees them.
	if (diag) {
		using idni::parser_strings::label;
		using idni::parser_strings::messages;
		bool over = G.size() >= static_cast<size_t>(UINT32_MAX);
		if (over) diag->error(idni::diagnostics::code::out_of_range,
			messages::too_many_productions,
			{{ label::limit, static_cast<size_t>(UINT32_MAX) }});
		for (size_t p = 0; !over && p != G.size(); ++p) {
			if (G[p].second.size() > static_cast<size_t>(UINT16_MAX)) {
				diag->error(idni::diagnostics::code::out_of_range,
					messages::too_many_conjuncts,
					{{ label::limit, static_cast<size_t>(UINT16_MAX) }});
				over = true;
				break;
			}
			for (size_t c = 0; c != G[p].second.size(); ++c)
				if (G[p].second[c].size()
						> static_cast<size_t>(UINT16_MAX))
				{
					diag->error(
						idni::diagnostics::code::out_of_range,
						messages::too_many_literals,
						{{ label::limit,
							static_cast<size_t>(UINT16_MAX) }});
					over = true;
					break;
				}
		}
		if (over) return;
	}
	// an empty value would make the nonterminal nullable
	for (auto& [name, values] : opt_.dynamic)
		if (std::erase(values, std::basic_string<C>{}) && diag)
			diag->error(idni::diagnostics::code::invalid_argument,
				idni::parser_strings::messages::dynamic_empty_value,
				{{ idni::parser_strings::label::name,
					to_std_string(name) }});
	for (auto& [name, values] : opt_.dynamic)
		if (std::erase_if(values, [](const auto& v) {
				return !dynamic_terminals(v); }) && diag)
			diag->error(idni::diagnostics::code::invalid_argument,
				idni::parser_strings::messages::dynamic_invalid_utf8,
				{{ idni::parser_strings::label::name,
					to_std_string(name) }});
	for (const auto& [name, values] : opt_.dynamic)
		host_dynamic_values(nt(name), values);
	runtime_base_ = G.size();
	find_lookaheads(diag);
	compute_nullables();
	// set guards to create ntsm: nt -> prod rule map
	// the cycles depend on the guards, which a variant can change after
	// the load, so negation_cycles() gives them and the load does not
	set_enabled_productions(opt_.enabled_guards);
	if (diag) diag->append(check_lookaheads().report());
	apply_prefixes(opt_.negation_prefix, opt_.conjunct_prefix);
	runtime_base_ = G.size();
	//DBG(print_data(std::cout << "\n", "\t") << "\n\n";)
}
template <typename C, typename T>
idni::diagnostics::result<void> grammar<C, T>::check_lookaheads() {
	idni::diagnostics::result<void> r;
	bool ok = true;
	for (const auto& [n, reason] : lookahead_rejects_) {
		if (!reported_lookahead_rejects_.insert(n).second) continue;
		ok = false;
		const lit<C, T>& a = G[lookahead_prods_.at(n).second]
			.second[0][0];
		r.report().error(idni::diagnostics::code::invalid_argument,
			idni::parser_strings::messages::lookahead_argument,
			{{ idni::parser_strings::label::name,
				a.nt() && is_icase_literal(a.n())
					? icase_form(a.n())
					: a.to_std_string(from_cstr<C>("null")) },
			 { idni::parser_strings::label::value, reason }});
	}
	if (!ok) return r;
	return r.with_value();
}
template <typename C, typename T>
void grammar<C, T>::find_lookaheads(idni::diagnostics::report* diag) {
	using idni::parser_strings::label;
	using idni::parser_strings::messages;
	auto fail = [&](size_t p) {
		if (diag) diag->error(idni::diagnostics::code::invalid_argument,
			messages::lookahead_shape,
			{{ label::name, G[p].first.to_std_string() }});
	};
	auto has_lookahead = [this](size_t p) {
		for (const lits<C, T>& c : G[p].second)
			if (c.la != lookahead::none) return true;
		return false;
	};
	for (size_t p = 0; p != runtime_base_; ++p) {
		if (!is_source(p) || !has_lookahead(p)) continue;
		const auto& cs = G[p].second;
		// a lookahead class is a nonterminal of this one production
		if (!G[p].first.nt() || cs.size() != 1 || cs[0].size() != 1
			|| cs[0].neg || grdm.contains(p)
			|| lookahead_prods_.contains(G[p].first.n()))
				{ fail(p); continue; }
		lookahead_prods_[G[p].first.n()] = { cs[0].la, p };
	}
	for (size_t p = 0; p != runtime_base_; ++p)
		if (is_source(p) && !has_lookahead(p) && G[p].first.nt()
			&& lookahead_prods_.contains(G[p].first.n()))
				fail(p);
}
// The source unbinds before its fields move, so the repository keeps their
// values for the bind of this grammar.
template <typename C, typename T>
grammar<C, T>::grammar(grammar&& o) : grammar(std::move(o), o.release_options())
{}
template <typename C, typename T>
grammar<C, T>::grammar(grammar&& o, options_repository* repo)
	: opt_(std::move(o.opt_)), nts_handle_(std::move(o.nts_handle_)),
	  descriptions_(std::move(o.descriptions_)),
	  nts(o.nts), start(std::move(o.start)), cc_fns(std::move(o.cc_fns)),
	  ntsm(std::move(o.ntsm)), ntsm_by_nt(std::move(o.ntsm_by_nt)),
	  grdm(std::move(o.grdm)), guards(std::move(o.guards)),
	  nullables(std::move(o.nullables)),
	  lookaround_nullables_(std::move(o.lookaround_nullables_)),
	  lookaround_components_(std::move(o.lookaround_components_)),
	  lookaround_component_members_(std::move(o.lookaround_component_members_)),
	  first_sets_(std::move(o.first_sets_)),
	  nt_kinds_(std::move(o.nt_kinds_)),
	  conjunctives(std::move(o.conjunctives)),
	  split_prods_(std::move(o.split_prods_)),
	  split_sources_(std::move(o.split_sources_)),
	  prefix_edits_(std::move(o.prefix_edits_)),
	  negation_prefixes_(std::move(o.negation_prefixes_)),
	  suffix_index_(std::move(o.suffix_index_)),
	  suffix_nt_(std::move(o.suffix_nt_)),
	  suffix_list_(std::move(o.suffix_list_)),
	  source_heads_(std::move(o.source_heads_)),
	  prefix_prods_(std::move(o.prefix_prods_)),
	  prefix_rule_prods_(std::move(o.prefix_rule_prods_)),
	  prefixes_found_(o.prefixes_found_),
	  prefixes_applied_(o.prefixes_applied_),
	  conjunct_applied_(o.conjunct_applied_),
	  negation_prods_(std::move(o.negation_prods_)), G(std::move(o.G)),
	  runtime_base_(o.runtime_base_),
	  runtime_nts_(std::move(o.runtime_nts_)), changes_(o.changes_),
	  last_change_(o.last_change_), numbers_(std::move(o.numbers_)),
	  linked_(std::move(o.linked_)), unnumbered_(o.unnumbered_),
	  cc_char_prods_(std::move(o.cc_char_prods_)),
	  cc_char_prod_ids_(std::move(o.cc_char_prod_ids_)),
	  regular_leaf_prods_(std::move(o.regular_leaf_prods_)),
	  regular_leaf_prod_ids_(std::move(o.regular_leaf_prod_ids_)),
	  cc_ps_states_(std::move(o.cc_ps_states_)),
	  cc_active_guards_(std::move(o.cc_active_guards_)),
	  cc_prod_exprs_(std::move(o.cc_prod_exprs_)),
	  class_exprs_(std::move(o.class_exprs_)),
	  cc_inner_nts_(std::move(o.cc_inner_nts_)),
	  cc_excluded_nts_(std::move(o.cc_excluded_nts_)),
	  cc_source_prods_(std::move(o.cc_source_prods_)),
	  lookahead_prods_(std::move(o.lookahead_prods_)),
	  lookahead_rejects_(std::move(o.lookahead_rejects_)),
	  long_lookaheads_(std::move(o.long_lookaheads_)),
	  reported_lookahead_rejects_(std::move(o.reported_lookahead_rejects_)),
	  dynamic_(std::move(o.dynamic_)),
	  dynamic_idx_(std::move(o.dynamic_idx_)),
	  pending_(std::move(o.pending_)), active_grow_(o.active_grow_),
	  cycle_report_(std::move(o.cycle_report_)),
	  regular_(std::move(o.regular_)), class_tests_(o.class_tests_),
	  kept_tables_(std::move(o.kept_tables_)),
	  tables_guards_(std::move(o.tables_guards_))
{
	if (!repo) return;
	auto r = bind_to(*repo);
	DBG(assert(!r.has_error() && "a moved grammar binds its options");)
}
template <typename C, typename T>
grammar<C, T>::~grammar() { unbind_options(); }
template <typename C, typename T>
const typename grammar<C, T>::options& grammar<C, T>::opt() const {
	return opt_;
}
template <typename C, typename T>
idni::diagnostics::result<void> grammar<C, T>::bind_options() {
	idni::diagnostics::result<void> r;
	if (options_repo_) return r;
	// qualified, because grammar::options names the struct of the fields
	options_repository& repo = idni::options();
	if (!r.merge_ok(repo.declare(grammar_option_set()))) return r;
	r.merge(bind_to(repo));
	return r;
}
template <typename C, typename T>
idni::diagnostics::result<void> grammar<C, T>::bind_to(
	options_repository& repo)
{
	using ids_codec   = detail::nonterminal_ids_codec<C, T>;
	using paths_codec = detail::nonterminal_paths_codec<C, T>;
	idni::diagnostics::result<void> r;
	options_repo_ = &repo;
	// a grammar can outlive the repository, so it must forget it then
	repo.add_detach(this, [this] { options_repo_ = nullptr; });
	const ids_codec ids{ &nts };
	const paths_codec paths{ &nts };
	auto rebuild = [this] { set_enabled_productions(opt_.enabled_guards); };
	// variant is written through its field, so its hook does not run again
	auto match_variant = [this] {
		// profiles may share guards, so the selected one keeps its name
		if (auto it = opt_.variants.find(opt_.variant);
			it != opt_.variants.end() && it->second == opt_.enabled_guards)
			return;
		opt_.variant.clear();
		for (const auto& [name, guards] : opt_.variants)
			if (guards == opt_.enabled_guards) {
				opt_.variant = name;
				break;
			}
	};
	auto& sh = opt_.shaping;
	r.merge(repo.bind("auto-disambiguate", opt_.auto_disambiguate));
	r.merge(repo.bind("nodisambig-list", opt_.nodisambig_list, ids));
	r.merge(repo.bind("trim-terminals", sh.trim_terminals));
	r.merge(repo.bind("inline-char-classes", sh.inline_char_classes));
	r.merge(repo.bind("derive-char-classes", opt_.derive_char_classes,
		rebuild));
	r.merge(repo.bind("trim", sh.to_trim, ids));
	r.merge(repo.bind("trim-children", sh.to_trim_children, ids));
	r.merge(repo.bind("trim-children-terminals",
		sh.to_trim_children_terminals, ids));
	r.merge(repo.bind("dont-trim-terminals-of", sh.dont_trim_terminals_of,
		ids));
	r.merge(repo.bind("inline", sh.to_inline, paths));
	r.merge(repo.bind("enabled-productions", opt_.enabled_guards,
		detail::string_set_codec{}, [rebuild, match_variant] {
			rebuild();
			match_variant();
		}));
	// the class analysis rejects the start rule
	r.merge(repo.bind("start", start, detail::start_codec<C, T>{ &nts },
		rebuild));
	r.merge(repo.bind("char-classes", cc_fns,
		detail::char_classes_codec<C, T>{ &nts }, [this] {
			nt_kinds_.clear();
			drop_char_class_caches();
			set_enabled_productions(opt_.enabled_guards);
		}));
	r.merge(repo.bind("regular", opt_.regular, ids));
	r.merge(repo.bind("regular-except", opt_.regular_except, ids));
	r.merge(repo.bind("regular-scan", opt_.regular_scan));
	r.merge(repo.bind("negation-prefix", opt_.negation_prefix, [this] {
		apply_negation_prefixes(opt_.negation_prefix);
	}));
	r.merge(repo.bind("conjunct-prefix", opt_.conjunct_prefix, [this] {
		apply_conjunct_prefixes(opt_.conjunct_prefix);
	}));
	r.merge(repo.bind("highlight-auto", opt_.highlight_heuristics));
	r.merge(repo.bind("highlight", opt_.highlights,
		detail::highlights_codec{}));
	r.merge(repo.bind("highlight-variant", opt_.highlight_variant,
		detail::highlight_variant_codec{}));
	r.merge(repo.bind("dynamic", opt_.dynamic, detail::dynamic_codec<C>{
			std::is_same_v<C, char> && std::is_same_v<T, char32_t> },
		[this] { apply_dynamic_values(); }));
	// variants binds first, so the codec of variant sees the profiles
	r.merge(repo.bind("variants", opt_.variants,
		detail::variants_codec{}, match_variant));
	r.merge(repo.bind("variant", opt_.variant,
		detail::variant_codec{ &opt_.variants }, [this] {
			auto it = opt_.variants.find(opt_.variant);
			if (it == opt_.variants.end()) return;
			options_repo_->set<option_list>("enabled-productions",
				option_list(it->second.begin(), it->second.end()));
		}));
	r.merge(repo.bind("api", opt_.api, detail::api_codec<C, T>{ &nts,
		[this](size_t nt) {
			std::set<std::string> dynamic;
			for (const auto& [name, values] : opt_.dynamic)
				dynamic.insert(to_std_string(name));
			return api_target(nt, dynamic);
		} }));
	return r;
}
template <typename C, typename T>
void grammar<C, T>::unbind_options() {
	if (!options_repo_) return;
	for (const auto& o : grammar_option_set().options)
		options_repo_->unbind(o.name);
	options_repo_->remove_detach(this);
	options_repo_ = nullptr;
}
template <typename C, typename T>
options_repository* grammar<C, T>::release_options() {
	options_repository* repo = options_repo_;
	unbind_options();
	return repo;
}
// one call for a host that selects a profile by a name of its own language
template <typename C, typename T>
idni::diagnostics::result<void> grammar<C, T>::set_variant(
	const std::string& name)
{
	namespace ps = idni::parser_strings;
	idni::diagnostics::result<void> r;
	auto it = opt_.variants.find(name);
	if (it == opt_.variants.end())
		return r.with_error(idni::diagnostics::code::not_found,
			ps::messages::unknown_variant, { { ps::label::name, name } });
	// a host can select the same profile before each parse, and a rebuild
	// costs milliseconds
	if (name == opt_.variant && it->second == opt_.enabled_guards)
		return r.with_value();
	// a bound grammar writes through the repository, so its hooks run
	if (options_repo_) {
		r.merge(options_repo_->set("variant", option_value(name)));
		return r;
	}
	set_enabled_productions(it->second);
	opt_.variant = name;
	return r.with_value();
}
template <typename C, typename T>
bool grammar<C, T>::swap_guard_tables(const std::set<std::string>& grds) {
	auto kept = kept_tables_.find(grds);
	const bool found = kept != kept_tables_.end();
	if (!found) {
		if (kept_tables_.size() >= most_kept_tables) kept_tables_.clear();
		kept = kept_tables_.try_emplace(grds).first;
	}
	auto aside = kept_tables_.extract(kept);
	const bool whole = !first_sets_.empty();
	auto tables = std::apply([](auto&... t) { return std::tie(t...); },
		aside.mapped());
	guard_tables().swap(tables);
	aside.key() = tables_guards_;
	// the tables of a new set start from the classes of the one before
	if (!found) cc_fns = std::get<decltype(cc_fns)&>(tables),
		cc_active_guards_ = std::get<decltype(cc_active_guards_)&>(tables);
	if (whole) kept_tables_.insert(std::move(aside));
	return found;
}
template <typename C, typename T>
void grammar<C, T>::set_enabled_productions(const std::set<std::string>& grds) {
	// the first call has no tables to keep, and one with the same guards
	// follows a change of the productions
	const bool changed = !changes_ || grds == tables_guards_;
	if (changed) kept_tables_.clear(), numbers_.clear(), regular_.clear();
	const bool kept = !changed && swap_guard_tables(grds);
	opt_.enabled_guards = tables_guards_ = grds;
	number_state();
	if (kept) return;
	// the class analysis below changes cc_fns
	nt_kinds_.clear();
	std::set<size_t> gids; // ids of enabled guards
	for (size_t gid = 0; gid != guards.size(); ++gid)
		if (opt_.enabled_guards.count(guards[gid]))
			gids.insert(gid);
	ntsm.clear(), ntsm_by_nt.assign(nts.size(), {});
	for (size_t n = 0; n != G.size(); ++n) {
		if (is_retired(n)) continue;
		if (cc_char_prod_ids_.count(n)) continue;
		if (regular_leaf_prod_ids_.count(n)) continue;
		if (auto s = split_prods_.find(n); s != split_prods_.end()
			&& !(conjunct_applied_ && s->second)) continue;
		auto it = grdm.find(n); // if not guarded or guard is enabled
		if (it == grdm.end() || gids.count(it->second))
			ntsm[G[n].first].insert(n);
	}
	for (const auto& [l, ps] : ntsm) if (l.nt()) ntsm_by_nt[l.n()] = ps;
	apply_derived_char_classes();
	compute_nt_kinds();
	compute_lookaround_nullables();
	first_sets_ = make_first_sets(first_join::all);
	// a guard change can open or close a cycle, and each grammar change
	// ends here
	check_negation_cycles();
	check_long_lookaheads();
}
template <typename C, typename T>
void grammar<C, T>::check_long_lookaheads() {
	for (auto it = long_lookaheads_.begin(); it != long_lookaheads_.end();) {
		const auto [n, r] = *it;
		const lit<C, T> from = nt(r);
		const regular_info<T>& ri = regular(from);
		std::string reason;
		if (!ri.is_regular(r)) {
			auto f = ri.reasons.find(r);
			reason = f != ri.reasons.end() ? f->second : "not regular";
		} else if (const auto& fixed = regular_dfa_rules(from);
			r >= fixed.size() || !fixed[r])
				reason = "a rule that it uses has a complement";
		if (reason.empty()) { ++it; continue; }
		lookahead_rejects_[n] = std::move(reason);
		if (n < nt_kinds_.size())
			nt_kinds_[n] = static_cast<uint8_t>((nt_kinds_[n]
				& ~long_lookahead_kind) | rejected_lookahead_kind);
		it = long_lookaheads_.erase(it);
	}
}
template <typename C, typename T>
void grammar<C, T>::derive_char_classes(bool on) {
	opt_.derive_char_classes = on;
	set_enabled_productions(opt_.enabled_guards);
}
template <typename C, typename T>
void grammar<C, T>::exclude_from_char_classes(
	const std::set<size_t>& excluded)
{
	cc_excluded_nts_ = excluded;
	set_enabled_productions(opt_.enabled_guards);
}
template <typename C, typename T>
void grammar<C, T>::apply_derived_char_classes() {
	// Save the active accept cache of every derived class under the guard
	// state it belongs to.
	for (size_t nt : cc_fns.derived)
		cc_ps_states_[nt][cc_active_guards_[nt]] = cc_fns.ps[nt];
	cc_prod_exprs_.clear(), cc_inner_nts_.clear();
	// cache the enabled source productions of every rule once
	cc_source_prods_.clear();
	for (size_t p = 0; p < runtime_base_; ++p) {
		if (!is_source(p) || !G[p].first.nt()) continue;
		if (auto it = grdm.find(p); it != grdm.end()
			&& !opt_.enabled_guards.count(guards[it->second]))
				continue;
		cc_source_prods_[G[p].first.n()].push_back(p);
	}
	class_exprs_.clear();
	apply_lookaheads();
	if (!opt_.derive_char_classes) {
		for (size_t nt : cc_fns.derived) cc_fns.fns.erase(nt);
		cc_fns.derived.clear(), cc_active_guards_.clear();
		return;
	}
	cc_walk w;
	for (size_t p = 0; p < runtime_base_; ++p)
		if (is_source(p) && G[p].first.nt())
			single_char_rule(G[p].first.n(), w);
	std::set<size_t> now_derived;
	for (const cc_rule_info<T>& e : classify_cc_walk(w)) {
		if (e.st == cc_rule_info<T>::state::rejected) continue;
		// an unused rule stays an ordinary rule, not a class
		if (e.st == cc_rule_info<T>::state::unused) continue;
		// a derived or inner rule keeps one predicate per production
		for (size_t p : enabled_source_prods(e.nt))
			if (auto it = w.prod_expr.find(p);
				it != w.prod_expr.end())
					cc_prod_exprs_[p] = it->second;
		if (e.st == cc_rule_info<T>::state::inner) {
			cc_inner_nts_.insert(e.nt);
			continue;
		}
		// never overwrite or remove a predefined class
		if (cc_fns.is_fn(e.nt) && !cc_fns.is_derived(e.nt)) continue;
		now_derived.insert(e.nt);
		cc_fns.fns[e.nt] = e.fn;
		class_exprs_[e.nt] = w.expr.at(e.nt);
		cc_active_guards_[e.nt] = e.guards;
		cc_fns.ps[e.nt] = cc_ps_states_[e.nt][e.guards];
	}
	for (size_t nt : cc_fns.derived)
		if (!now_derived.count(nt)) cc_fns.fns.erase(nt);
	cc_fns.derived = std::move(now_derived);
	for (auto it = cc_active_guards_.begin();
		it != cc_active_guards_.end();)
			if (!cc_fns.derived.count(it->first))
				it = cc_active_guards_.erase(it);
			else ++it;
}
template <typename C, typename T>
void grammar<C, T>::apply_lookaheads() {
	// a write of char-classes replaces cc_fns, so the classes come back here
	for (const auto& [n, src] : lookahead_prods_)
		cc_fns.lookaheads[n] = src.first;
	lookahead_rejects_.clear(), long_lookaheads_.clear();
	cc_walk w;
	for (const auto& [n, src] : lookahead_prods_) {
		const lit<C, T>& a = G[src.second].second[0][0];
		std::optional<cc_expr<T>> e;
		const char* reason = nullptr;
		if (a.nt()) {
			const size_t r = a.n();
			const bool ahead = src.first == lookahead::ahead
				|| src.first == lookahead::not_ahead;
			e = single_char_rule(r, w);
			// check_long_lookaheads() runs the regular test of r later
			if (!e && ahead && nullables.contains(r))
				lookahead_rejects_[n] = "nullable rule";
			else if (!e && ahead && !lookahead_prods_.contains(r)
				&& !cc_fns.is_eof_fn(r) && !cc_excluded_nts_.count(r))
					long_lookaheads_[n] = r;
			else if (!e) {
				auto it = w.reason.find(r);
				lookahead_rejects_[n] = it != w.reason.end()
					? it->second : std::string("rejected");
			}
		} else if (a.is_null()) reason = "null literal";
		else if (is_invalid_terminal(a.t())) reason = "eof literal";
		else {
			e.emplace();
			e->k = cc_expr<T>::kind::eq;
			e->ch = a.t();
		}
		if (reason) lookahead_rejects_[n] = reason;
		// an empty any_of matches no character, as the predicate below
		class_exprs_[n] = e ? *e : cc_expr<T>{};
		if (e) cc_fns.fns[n] = [x = std::move(*e)](T c) { return x(c); };
		else cc_fns.fns[n] = [](T) { return false; };
	}
}
template <typename C, typename T>
void grammar<C, T>::productions_enable(const std::string& guard) {
	opt_.enabled_guards.insert(guard);
	set_enabled_productions(opt_.enabled_guards);
}
template <typename C, typename T>
void grammar<C, T>::productions_disable(const std::string& guard) {
	opt_.enabled_guards.erase(guard);
	set_enabled_productions(opt_.enabled_guards);
}
template <typename C, typename T>
idni::diagnostics::result<void> grammar<C, T>::add_dynamic(
	const std::basic_string<C>& nt_name,
	const std::vector<std::basic_string<C>>& values)
{
	idni::diagnostics::result<void> r;
	// an empty value would make the nonterminal nullable
	for (const auto& v : values) if (v.empty())
		return r.with_error(idni::diagnostics::code::invalid_argument,
			idni::parser_strings::messages::dynamic_empty_value,
			{{ idni::parser_strings::label::name,
				to_std_string(nt_name) }});
	for (const auto& v : values) if (!dynamic_terminals(v))
		return r.with_error(idni::diagnostics::code::invalid_argument,
			idni::parser_strings::messages::dynamic_invalid_utf8,
			{{ idni::parser_strings::label::name,
				to_std_string(nt_name) }});
	auto l = nt(nt_name);
	auto& idx_for_l = dynamic_idx_[l];
	auto& kept = opt_.dynamic[nt_name];
	std::set<std::basic_string<C>> seen;
	// a committed value becomes a host value, so the option must list it
	for (const auto& v : values) {
		auto it = idx_for_l.find(v);
		bool already = it != idx_for_l.end() &&
			dynamic_[it->second].st == dynamic_entry::state::host;
		if (!already && seen.insert(v).second) kept.push_back(v);
	}
	// a new setup production would sit above the run-time ones
	const kept_dynamic committed = clear_runtime();
	host_dynamic_values(l, values);
	runtime_base_ = G.size();
	for (const auto& [cl, value] : committed)
		add_committed_dynamic(cl, value);
	compute_nullables();
	set_enabled_productions(opt_.enabled_guards);
	return r;
}
// The option holds every host value, so a host value it lacks retires.
template <typename C, typename T>
void grammar<C, T>::apply_dynamic_values() {
	// a new setup production would sit above the run-time ones
	const kept_dynamic committed = clear_runtime();
	for (auto& [idx, e] : dynamic_) {
		if (e.st != dynamic_entry::state::host) continue;
		auto it = opt_.dynamic.find(nts.get(e.l.n()));
		if (it == opt_.dynamic.end() || std::find(it->second.begin(),
			it->second.end(), e.value) == it->second.end())
				retire(idx);
	}
	for (const auto& [name, values] : opt_.dynamic)
		host_dynamic_values(nt(name), values);
	runtime_base_ = G.size();
	for (const auto& [l, value] : committed)
		add_committed_dynamic(l, value);
	compute_nullables();
	set_enabled_productions(opt_.enabled_guards);
}
template <typename C, typename T>
void grammar<C, T>::drop_char_class_caches() {
	// a run-time production that is not dynamic or a scan leaf is a class one
	for (size_t p = runtime_base_; p != G.size(); ++p)
		if (!dynamic_.contains(p) && !regular_leaf_prod_ids_.contains(p))
			cc_char_prod_ids_.insert(p);
	cc_ps_states_.clear(), cc_active_guards_.clear();
}
template <typename C, typename T>
void grammar<C, T>::host_dynamic_values(const lit<C, T>& l,
	const std::vector<std::basic_string<C>>& values)
{
	// a wide C copies a value as it is, so it can hold the invalid value,
	// which no suffix test that reaches l can read
	if constexpr (!std::is_same_v<C, char>
		&& terminal_traits<T>::has_invalid_value)
		if (l.nt() && std::any_of(values.begin(), values.end(),
			[](const std::basic_string<C>& v) {
				auto b = dynamic_terminals(v);
				return b && std::any_of(b->second.begin(), b->second.end(),
					[](T t) { return is_invalid_terminal(t); });
			})) note_suffix_reach(l.n());
	if (l.nt()) drop_negation_prefixes_of(l.n());
	auto& idx_for_l = dynamic_idx_[l];
	for (const std::basic_string<C>& v : values) {
		if (auto it = idx_for_l.find(v); it != idx_for_l.end()) {
			auto& e = dynamic_[it->second];
			if (e.st == dynamic_entry::state::host) continue;
			if (e.st == dynamic_entry::state::pending)
				unpend(it->second);
			bool need_link = e.st == dynamic_entry::state::retired;
			e.st = dynamic_entry::state::host;
			e.grown_by.clear(), e.confirmed = false;
			if (need_link) link(it->second);
			continue;
		}
		DBG(assert(!v.empty() && "a dynamic value is never empty");)
		auto body = dynamic_terminals(v);
		if (!body) continue;
		auto& [a, terminals] = *body;
		G.emplace_back(l, std::vector<lits<C, T>>{ a });
		size_t idx = G.size() - 1;
		dynamic_[idx] = dynamic_entry{ dynamic_entry::state::host, l, v,
			std::move(terminals), {}, false };
		idx_for_l[v] = idx;
		link(idx);
	}
}
template <typename C, typename T>
size_t grammar<C, T>::size() const { return G.size(); }
template <typename C, typename T>
lit<C, T> grammar<C, T>::operator()(const size_t&i) const  {return G[i].first; }
template <typename C, typename T>
const std::vector<lits<C, T>>& grammar<C, T>::operator[](const size_t& i)
	const {	return G[i].second; }
template <typename C, typename T>
size_t grammar<C, T>::len(const size_t& p, const size_t& c)
	const { return G[p].second[c].size(); }
template <typename C, typename T>
bool grammar<C, T>::nullable(lit<C, T> l) const {
	return (!l.nt() && l.is_null()) ||
		(l.nt() && (nullables.find(l.n()) != nullables.end()));
}
template <typename C, typename T>
bool grammar<C, T>::nullable_except(const lits<C, T>& s, size_t k) const {
	for (size_t i = 0; i < s.size(); ++i)
		if (i != k && !nullable(s[i])) return false;
	return true;
}
template <typename C, typename T>
size_t grammar<C, T>::n_conjs(size_t p) const {
	return G[p].second.size();
}
template <typename C, typename T>
bool grammar<C, T>::conjunctive(size_t p) const {
	return conjunctives.find(p) != conjunctives.end();
}
template <typename C, typename T>
bool grammar<C, T>::negation_prefix(size_t p, size_t c) const {
	return (prefixes_applied_ || conjunct_applied_) && p < prefix_prods_.size()
		&& prefix_prods_[p] && negation_prefixes_.contains({ p, c })
		&& prefix_applied(!G[p].second[c].neg);
}
template <typename C, typename T>
bool grammar<C, T>::has_negation_prefix(size_t p) const {
	for (size_t c = 0; c != n_conjs(p); ++c)
		if (negation_prefix(p, c)) return true;
	return has_split(p);
}
template <typename C, typename T>
bool grammar<C, T>::has_suffix_test(size_t p) const {
	for (size_t c = 0; c != n_conjs(p); ++c)
		if (suffix_of(p, c)) return true;
	return false;
}
template <typename C, typename T>
const typename grammar<C, T>::suffix_test* grammar<C, T>::suffix_of(size_t p,
	size_t c) const
{
	if (!conjunct_applied_ || suffix_sources_ || suffix_index_.empty())
		return nullptr;
	auto it = suffix_index_.find({ p, c });
	return it == suffix_index_.end() ? nullptr : &suffix_list_[it->second];
}
template <typename C, typename T>
const std::vector<typename grammar<C, T>::suffix_test>&
	grammar<C, T>::suffix_tests() const
{
	static const std::vector<suffix_test> none;
	return conjunct_applied_ && !suffix_sources_ ? suffix_list_ : none;
}
// P cannot match the empty string, so R P and the probe have one nullable
// value, and the switch needs no new grammar analysis.
template <typename C, typename T>
void grammar<C, T>::use_suffix_sources(bool on) {
	if (on == suffix_sources_ || (on && !conjunct_applied_)) return;
	suffix_sources_ = on;
	for (const prefix_edit& e : prefix_edits_)
		if (e.positive && suffix_index_.contains(e.mark))
			G[e.prod].second[e.conj] = on ? e.old_body : e.new_body;
}
template <typename C, typename T>
const lits<C, T>& grammar<C, T>::source_conjunct(size_t p, size_t c) const {
	for (const prefix_edit& e : prefix_edits_)
		if (e.prod == p && e.conj == c && prefix_applied(e.positive))
			return e.old_body;
	return G[p].second[c];
}
template <typename C, typename T>
bool grammar<C, T>::accepts_each_string(size_t n) const {
	if (lookahead_prods_.contains(n) || cc_fns.is_fn(n)
		|| n >= ntsm_by_nt.size() || ntsm_by_nt[n].empty()) return false;
	// regular() reads each rule that n reaches, so a large tail stays old
	static constexpr size_t max_rules = 8;
	std::vector<size_t> todo{ n };
	std::set<size_t> seen{ n }, classes;
	while (!todo.empty()) {
		const size_t m = todo.back();
		todo.pop_back();
		for (size_t p : ntsm_by_nt[m]) {
			const auto& cs = G[p].second;
			// a variant can disable a guarded production after the load
			if (cs.size() != 1 || cs[0].neg || grdm.contains(p)) return false;
			for (const lit<C, T>& l : cs[0]) {
				if (!l.nt()) continue;
				if (cc_fns.is_fn(l.n())) { classes.insert(l.n()); continue; }
				if (lookahead_prods_.contains(l.n())
					|| l.n() >= ntsm_by_nt.size()) return false;
				if (!seen.insert(l.n()).second) continue;
				if (seen.size() > max_rules) return false;
				todo.push_back(l.n());
			}
		}
	}
	// a variant can enable a production that reads the invalid value
	if constexpr (terminal_traits<T>::has_invalid_value) {
		for (size_t m : seen) if (m < source_heads_.size())
			for (size_t p : source_heads_[m])
				if (!ntsm_by_nt[m].contains(p))
					for (const lits<C, T>& cj : G[p].second)
						if (reads_invalid_terminal(cj, source_heads_))
							return false;
		// a derived class holds only the productions that are on now
		for (size_t c : classes)
			if (cc_fns.is_derived(c) && reads_invalid_terminal(
				{ lit<C, T>(c, &nts) }, source_heads_)) return false;
	}
	auto& ri = regular(lit<C, T>(n, &nts));
	// a class with no character in the store can still read a value above
	// U+10FFFF, and then the store misses a string of the tail
	if constexpr (terminal_traits<T>::has_invalid_value)
		for (size_t c : classes) {
			if (ri.empty_classes.contains(c)) return false;
			// a derived class gets its set from its rule, not from chars_of
			if (auto e = ri.exprs.find(c); e != ri.exprs.end()
				&& e->second == ri.store.empty_set()) return false;
		}
	auto it = ri.exprs.find(n);
	return it != ri.exprs.end() && it->second == free_tail(ri.store);
}
template <typename C, typename T>
regular::expr grammar<C, T>::free_tail(regular::store<T>& rs) const {
	// a decoder gives the invalid value for bad input,
	// and a free tail stops there
	if constexpr (terminal_traits<T>::has_invalid_value) {
		const regular::code bad = regular::store<T>::to_code(
			terminal_traits<T>::invalid_value());
		return rs.star(rs.chars(0, bad - 1));
	} else return rs.all();
}
// ~(P R) with R that accepts each string holds on [i, j] when no k <= j has
// P on [i, k], and (P R) when some k does. The rewrite drops R, and the
// parser keeps each such k.
template <typename C, typename T>
void grammar<C, T>::find_negation_prefixes() {
	prefixes_found_ = true;
	// the productions of M, each with one positive conjunct and a free tail
	auto strip_rule = [&](size_t m) -> std::optional<rule_bodies> {
		auto r = source_bodies(m);
		if (r) for (auto& [q, b] : *r) {
			if (auto s = strip_free_tail(b)) b = std::move(*s);
			else return std::nullopt;
		}
		return r;
	};
	// the one nonterminal of the one production of the rule m
	auto unit_target = [&](size_t m) -> std::optional<size_t> {
		std::optional<size_t> r;
		if (prefix_dynamic_nt(m)) return r;
		for (size_t q = 0; q != runtime_base_; ++q) {
			if (!is_source(q) || !G[q].first.nt() || G[q].first.n() != m) continue;
			const auto& cs = G[q].second;
			if (r || cs.size() != 1 || cs[0].neg
				|| cs[0].la != lookahead::none) return std::nullopt;
			std::optional<size_t> n;
			for (const lit<C, T>& l : cs[0]) {
				if (l.is_null()) continue;
				if (n || !l.nt()) return std::nullopt;
				n = l.n();
			}
			if (!n || *n == m) return std::nullopt;
			r = n;
		}
		return r;
	};
	// a lookaround reads its argument over one span, not over prefixes
	std::set<size_t> look_args;
	for (const auto& [n, kp] : lookahead_prods_)
		for (const lit<C, T>& l : G[kp.second].second[0])
			if (l.nt()) look_args.insert(l.n());
	if constexpr (terminal_traits<T>::has_invalid_value)
		source_heads_ = source_heads();
	size_t made = 0;
	const size_t n_source = runtime_base_;
	for (size_t p = 0; p != n_source; ++p) {
		if (!is_source(p) || !conjunctive(p) || !G[p].first.nt()
			|| cc_fns.is_fn(G[p].first.n())
			|| look_args.contains(G[p].first.n())) continue;
		for (size_t c = 0; c != G[p].second.size(); ++c) {
			const lits<C, T>& cj = G[p].second[c];
			if (!prefix_candidate(p, c)) continue;
			const bool positive = !cj.neg;
			size_t ep = p, ec = c;
			if (cj.neg && cj.size() == 1 && cj[0].nt()) {
				const auto& ps = prod_ids_of_literal(cj[0]);
				if (ps.size() == 1 && negation_prods_.contains(
					*ps.begin()) && G[*ps.begin()].second.size() == 1)
						ep = *ps.begin(), ec = 0;
			}
			const lits<C, T> body = G[ep].second[ec];
			if (prefix_has_dynamic(body)) continue;
			std::set<size_t> uses;
			auto note = [&](const lits<C, T>& b) {
				for (const lit<C, T>& l : b) if (l.nt()) uses.insert(l.n());
			};
			auto note_rule = [&](size_t m) {
				for (size_t q = 0; q != runtime_base_; ++q)
					if (is_source(q) && G[q].first.nt() && G[q].first.n() == m)
						for (const lits<C, T>& b : G[q].second) note(b);
			};
			note(body);
			// R stops at an invalid terminal. When R, P and c cannot read
			// one, the parser bounds a span after the last invalid terminal.
			auto head_test = [&](const lits<C, T>& hb) {
				if (!positive) return false;
				auto h = strip_free_head(hb);
				if (!h || reads_invalid_terminal(hb, source_heads_))
					return false;
				for (const lit<C, T>& l : hb)
					if (!l.is_null()) { note_rule(l.n()); break; }
				return add_suffix_test(p, c, *h, body, std::move(uses), made);
			};
			std::optional<lits<C, T>> nb = strip_free_tail(body);
			lits<C, T> one;
			for (const lit<C, T>& l : body) if (!l.is_null()) one.push_back(l);
			if (!nb && one.size() == 1 && one[0].nt()) {
				auto rs = strip_rule(one[0].n());
				note_rule(one[0].n());
				// A unit rule preserves its target language.
				for (size_t m = one[0].n(), d = 0; !rs && d != 8; ++d) {
					auto u = unit_target(m);
					if (!u) break;
					m = *u, rs = strip_rule(m), note_rule(m);
				}
				if (!rs) {
					auto hs = source_bodies(one[0].n());
					// a probe gets the guard of p, not of the group
					if (hs && hs->size() == 1
						&& !grdm.contains(hs->front().first)
						&& head_test(hs->front().second)) continue;
					if (positive) split_prefix_conjunct(p, c, one[0].n(),
						std::move(uses), made);
					continue;
				}
				lits<C, T> x(body);
				x.clear(), x.push_back(add_prefix_rule("__P_", *rs, made));
				nb = std::move(x);
			}
			if (!nb && head_test(body)) continue;
			if (!nb) continue;
			prefix_edits_.push_back({ ep, ec, body, std::move(*nb), { p, c },
				std::move(uses), positive });
			negation_prefixes_.insert({ p, c });
			if (prefix_prods_.size() <= p) prefix_prods_.resize(p + 1);
			prefix_prods_[p] = true;
		}
	}
}
template <typename C, typename T>
void grammar<C, T>::drop_negation_prefixes_of(size_t n) {
	std::erase_if(prefix_edits_, [&](const prefix_edit& e) {
		if (!e.uses.contains(n)) return false;
		if (prefix_applied(e.positive)) G[e.prod].second[e.conj] = e.old_body;
		negation_prefixes_.erase(e.mark);
		if (auto s = suffix_index_.find(e.mark); s != suffix_index_.end()) {
			const suffix_test& t = suffix_list_[s->second];
			suffix_nt_[t.probe] = false;
			if (t.optional()) suffix_nt_[t.qualified] = false;
			suffix_list_.erase(suffix_list_.begin()
				+ static_cast<std::ptrdiff_t>(s->second));
			suffix_index_.clear();
			for (size_t k = 0; k != suffix_list_.size(); ++k)
				suffix_index_[suffix_list_[k].at] = k;
		}
		if (e.split != SIZE_MAX) split_prods_[e.split] = false;
		return true;
	});
}
template <typename C, typename T>
typename grammar<C, T>::head_prods grammar<C, T>::source_heads() const {
	head_prods heads(nts.size());
	for (size_t q = 0; q != runtime_base_; ++q)
		if (is_source(q) && G[q].first.nt())
			heads[G[q].first.n()].push_back(q);
	return heads;
}
// The uses of a test hold only the rules that the conjunct names, so the
// drop of a deeper rule needs its reach.
template <typename C, typename T>
void grammar<C, T>::note_suffix_reach(size_t n) {
	const head_prods& heads = source_heads_;
	for (prefix_edit& e : prefix_edits_) {
		if (!e.positive || !suffix_index_.contains(e.mark)) continue;
		std::set<size_t> seen;
		std::vector<size_t> todo;
		auto visit = [&](const lit<C, T>& l) {
			if (l.nt() && seen.insert(l.n()).second) todo.push_back(l.n());
		};
		for (const lit<C, T>& l : e.old_body) visit(l);
		while (!todo.empty() && !seen.contains(n)) {
			const size_t m = todo.back();
			todo.pop_back();
			if (m < heads.size()) for (size_t p : heads[m])
				for (const lits<C, T>& cj : G[p].second)
					for (const lit<C, T>& l : cj) visit(l);
		}
		if (seen.contains(n)) e.uses.insert(n);
	}
}
// Host values do not define the source language of a dynamic rule.
template <typename C, typename T>
bool grammar<C, T>::prefix_dynamic_nt(size_t n) const {
	if (opt_.dynamic.contains(nts.get(n))) return true;
	for (const auto& [dl, m] : dynamic_idx_)
		if (dl.nt() && dl.n() == n) return true;
	return false;
}
template <typename C, typename T>
bool grammar<C, T>::prefix_has_dynamic(const lits<C, T>& b) const {
	for (const lit<C, T>& l : b)
		if (l.nt() && prefix_dynamic_nt(l.n())) return true;
	return false;
}
template <typename C, typename T>
std::optional<lits<C, T>> grammar<C, T>::strip_free_tail(lits<C, T> b) const {
	bool cut = false;
	for (;;) {
		while (!b.empty() && b.back().is_null()) b.pop_back();
		if (b.empty() || !b.back().nt()
			|| !accepts_each_string(b.back().n())) break;
		b.pop_back(), cut = true;
	}
	if (!cut || b.empty()) return std::nullopt;
	return b;
}
// P of R P or of [R c] P, when P cannot match the empty string. A body with
// a free tail gets the prefix test before this.
template <typename C, typename T>
std::optional<typename grammar<C, T>::free_head>
	grammar<C, T>::strip_free_head(const lits<C, T>& b) const
{
	size_t k = 0;
	while (k != b.size() && b[k].is_null()) ++k;
	free_head h;
	if (k != b.size() && b[k].nt())
		if (auto o = optional_head(b[k].n())) h = std::move(*o), ++k;
	bool cut = h.boundary.has_value();
	if (!cut) for (; k != b.size(); ++k) {
		if (b[k].is_null()) continue;
		if (!b[k].nt() || !accepts_each_string(b[k].n())) break;
		cut = true;
	}
	if (!cut) return std::nullopt;
	h.rest = b, h.rest.clear();
	for (; k != b.size(); ++k) if (!b[k].is_null()) h.rest.push_back(b[k]);
	const lits<C, T>& r = h.rest;
	if (std::all_of(r.begin(), r.end(),
		[this](const lit<C, T>& l) { return nullable(l)
			|| (l.nt() && lookaround_nullable(l.n())); }))
		return std::nullopt;
	return h;
}
// The class c of the rule o => null | R c, when c reads one terminal with a
// fixed test. The parser tests c on the terminal before a probe start.
template <typename C, typename T>
std::optional<typename grammar<C, T>::free_head>
	grammar<C, T>::optional_head(size_t o) const
{
	if (lookahead_prods_.contains(o)) return std::nullopt;
	auto bs = source_bodies(o);
	if (!bs || bs->size() != 2) return std::nullopt;
	bool empty = false;
	free_head h;
	for (const auto& [q, ob] : *bs) {
		if (grdm.contains(q)) return std::nullopt;
		lits<C, T> one;
		for (const lit<C, T>& l : ob) if (!l.is_null()) one.push_back(l);
		if (one.empty()) { empty = true; continue; }
		if (one.size() < 2) return std::nullopt;
		for (size_t k = 0; k + 1 != one.size(); ++k)
			if (!one[k].nt() || !accepts_each_string(one[k].n()))
				return std::nullopt;
		auto set = one_terminal(one.back());
		if (!set) return std::nullopt;
		h.boundary = one.back(), h.boundary_set = std::move(*set);
	}
	if (!empty || !h.boundary) return std::nullopt;
	return h;
}
// The literals that l matches one terminal with: a terminal, a fixed class,
// or a rule whose productions each hold one of them.
template <typename C, typename T>
std::optional<std::vector<lit<C, T>>> grammar<C, T>::one_terminal(
	const lit<C, T>& l) const
{
	auto fixed = [this](const lit<C, T>& x) {
		if (!x.nt()) return !x.is_null();
		return cc_fns.is_fn(x.n()) && !cc_fns.is_derived(x.n())
			&& !cc_fns.is_eof_fn(x.n()) && !is_lookahead_fn(x.n());
	};
	if (fixed(l)) return std::vector<lit<C, T>>{ l };
	if (lookahead_prods_.contains(l.n())) return std::nullopt;
	auto bs = source_bodies(l.n());
	if (!bs) return std::nullopt;
	std::vector<lit<C, T>> r;
	for (const auto& [q, b] : *bs) {
		lits<C, T> one;
		for (const lit<C, T>& x : b) if (!x.is_null()) one.push_back(x);
		if (grdm.contains(q) || one.size() != 1 || !fixed(one[0]))
			return std::nullopt;
		r.push_back(one[0]);
	}
	return r;
}
template <typename C, typename T>
bool grammar<C, T>::reads_invalid_terminal(const std::vector<lit<C, T>>& ls,
	const head_prods& heads) const
{
	if constexpr (!terminal_traits<T>::has_invalid_value) return false;
	else {
		const T bad = terminal_traits<T>::invalid_value();
		std::set<size_t> seen;
		std::vector<size_t> todo;
		auto reads = [&](const lit<C, T>& l) {
			if (l.is_null()) return false;
			if (!l.nt()) return is_invalid_terminal(l.t());
			if (seen.insert(l.n()).second) todo.push_back(l.n());
			return false;
		};
		for (const lit<C, T>& l : ls) if (reads(l)) return true;
		while (!todo.empty()) {
			const size_t m = todo.back();
			todo.pop_back();
			if (cc_fns.is_fn(m) && !cc_fns.is_derived(m)
				&& !lookahead_prods_.contains(m))
			{
				// eof has the invalid value as its test, but it reads no
				// terminal
				if (!cc_fns.is_eof_fn(m)
					&& !char_class_check(lit<C, T>(m, &nts), bad))
						return true;
				continue;
			}
			if (auto it = lookahead_prods_.find(m);
				it != lookahead_prods_.end())
			{
				if (reads(G[it->second.second].second[0][0])) return true;
				continue;
			}
			// a wide C copies a host value as it is, also the invalid value
			if (!std::is_same_v<C, char> && prefix_dynamic_nt(m)) return true;
			// not ntsm_by_nt: a variant can enable a production after the load
			if (m < heads.size()) for (size_t p : heads[m])
				for (const lits<C, T>& cj : G[p].second)
					for (const lit<C, T>& l : cj) if (reads(l)) return true;
		}
		return false;
	}
}
template <typename C, typename T>
bool grammar<C, T>::add_suffix_test(size_t p, size_t c, const free_head& h,
	const lits<C, T>& body, std::set<size_t> uses, size_t& made)
{
	suffix_test t{ { p, c },
		add_prefix_rule("__H_", { { p, h.rest } }, made).n() };
	if (h.boundary) t.boundary = *h.boundary,
		t.boundary_set = h.boundary_set, t.qualified =
			add_prefix_rule("__H_", { { p, h.rest } }, made).n();
	lits<C, T> x(body);
	x.clear(), x.push_back(nt(t.probe));
	prefix_edits_.push_back({ p, c, body, std::move(x), { p, c },
		std::move(uses), true });
	// the exact start of the optional form needs no largest start
	const size_t kept = t.optional() ? t.qualified : t.probe;
	if (suffix_nt_.size() <= kept) suffix_nt_.resize(kept + 1);
	suffix_nt_[kept] = true;
	suffix_index_[{ p, c }] = suffix_list_.size();
	suffix_list_.push_back(std::move(t));
	return true;
}
// the bodies of the rule m, each one positive conjunct with no dynamic rule
template <typename C, typename T>
std::optional<typename grammar<C, T>::rule_bodies>
	grammar<C, T>::source_bodies(size_t m) const
{
	rule_bodies r;
	if (prefix_dynamic_nt(m)) return std::nullopt;
	for (size_t q = 0; q != runtime_base_; ++q) {
		if (!is_source(q) || !G[q].first.nt() || G[q].first.n() != m) continue;
		const auto& cs = G[q].second;
		if (cs.size() != 1 || cs[0].neg || cs[0].la != lookahead::none
			|| prefix_has_dynamic(cs[0])) return std::nullopt;
		r.push_back({ q, cs[0] });
	}
	if (r.empty()) return std::nullopt;
	return r;
}
// The bodies of x, where a last optional part [O] gives the body without O
// and the body with each other alternative of O.
template <typename C, typename T>
std::optional<typename grammar<C, T>::rule_bodies>
	grammar<C, T>::tail_alternatives(size_t x) const
{
	auto bs = source_bodies(x);
	if (!bs) return bs;
	rule_bodies r;
	for (auto& [q, b] : *bs) {
		if (strip_free_tail(b)) { r.push_back({ q, b }); continue; }
		lits<C, T> head(b);
		while (!head.empty() && head.back().is_null()) head.pop_back();
		std::optional<rule_bodies> os;
		if (!head.empty() && head.back().nt() && head.back().n() != x
			&& !lookahead_prods_.contains(head.back().n()))
				os = source_bodies(head.back().n());
		bool empty = false;
		rule_bodies with;
		if (os) for (auto& [oq, ob] : *os) {
			if (grdm.contains(oq)) { empty = false; break; }
			if (std::all_of(ob.begin(), ob.end(),
				[](const lit<C, T>& l) { return l.is_null(); })) empty = true;
			else with.push_back({ q, ob });
		}
		if (!empty || with.empty()) { r.push_back({ q, b }); continue; }
		head.pop_back();
		r.push_back({ q, head });
		for (auto& [wq, ob] : with) {
			lits<C, T> e(head);
			for (const lit<C, T>& l : ob) if (!l.is_null()) e.push_back(l);
			r.push_back({ wq, std::move(e) });
		}
	}
	return r;
}
template <typename C, typename T>
lit<C, T> grammar<C, T>::add_prefix_rule(const char* prefix,
	const rule_bodies& bs, size_t& made)
{
	std::basic_string<C> name;
	do name = from_cstr<C>(prefix) + from_str<C>(std::to_string(made++));
	while (nts.find(name));
	const lit<C, T> m = nts(name);
	for (auto& [q, b] : bs) {
		G.emplace_back(m, std::vector<lits<C, T>>{ b });
		prefix_rule_prods_.insert(G.size() - 1);
		if (auto g = grdm.find(q); g != grdm.end())
			grdm[G.size() - 1] = g->second;
	}
	return m;
}
// X & (A | B R) holds as X & S on the spans of S => A, and as
// X & ~S & P with P => B elsewhere, so one span has one production.
template <typename C, typename T>
bool grammar<C, T>::split_prefix_conjunct(size_t p, size_t c, size_t x,
	std::set<size_t> uses, size_t& made)
{
	// a copied negation can name a __N_ rule that its own edit rewrites
	for (size_t k = 0; k != G[p].second.size(); ++k)
		if (k != c && G[p].second[k].neg) return false;
	auto alts = tail_alternatives(x);
	if (!alts) return false;
	rule_bodies exact, prefix;
	for (auto& [q, b] : *alts) {
		for (const lit<C, T>& l : b) if (l.nt()) uses.insert(l.n());
		if (auto s = strip_free_tail(b)) prefix.push_back({ q, *s });
		else exact.push_back({ q, b });
	}
	if (exact.empty() || prefix.empty()) return false;
	const lits<C, T> old = G[p].second[c];
	std::vector<lits<C, T>> cs = G[p].second;
	lits<C, T> nb(old), skip(old), test(old);
	nb.clear(), skip.clear(), test.clear();
	nb.push_back(add_prefix_rule("__S_", exact, made));
	skip.push_back(nb[0]), skip.neg = true;
	test.push_back(add_prefix_rule("__P_", prefix, made));
	cs[c] = skip, cs.push_back(test);
	const lit<C, T> head = G[p].first;
	G.emplace_back(head, std::move(cs));
	const size_t s = G.size() - 1, t = G[s].second.size() - 1;
	prefix_rule_prods_.insert(s), conjunctives.insert(s), split_prods_[s] = true;
	split_sources_[s] = p;
	if (auto g = grdm.find(p); g != grdm.end()) grdm[s] = g->second;
	prefix_edits_.push_back({ p, c, old, std::move(nb), { s, t },
		std::move(uses), true, s });
	negation_prefixes_.insert({ s, t });
	if (prefix_prods_.size() <= s) prefix_prods_.resize(s + 1);
	prefix_prods_[s] = true;
	return true;
}
template <typename C, typename T>
bool grammar<C, T>::has_split(size_t p) const {
	if (!conjunct_applied_) return false;
	for (const prefix_edit& e : prefix_edits_)
		if (e.prod == p && e.split != SIZE_MAX && split_prods_.at(e.split))
			return true;
	return false;
}
template <typename C, typename T>
size_t grammar<C, T>::choice_id(size_t p) const {
	if (split_sources_.empty()) return p;
	auto s = split_sources_.find(p);
	return s == split_sources_.end() ? p : s->second;
}
template <typename C, typename T>
void grammar<C, T>::apply_negation_prefixes(bool on) {
	apply_prefixes(on, conjunct_applied_);
}
template <typename C, typename T>
void grammar<C, T>::apply_conjunct_prefixes(bool on) {
	apply_prefixes(prefixes_applied_, on);
}
template <typename C, typename T>
void grammar<C, T>::apply_prefixes(bool negation, bool conjunct) {
	bool changed = false;
	if ((negation || conjunct) && !prefixes_found_) {
		const kept_dynamic committed = clear_runtime();
		find_negation_prefixes();
		runtime_base_ = G.size();
		for (const auto& [l, value] : committed)
			add_committed_dynamic(l, value);
		// a parser keeps the ids of the cleared run-time productions until
		// the change count moves
		changed = true;
	}
	const bool flip[2] = { negation != prefixes_applied_,
		conjunct != conjunct_applied_ };
	prefixes_applied_ = negation, conjunct_applied_ = conjunct;
	for (const prefix_edit& e : prefix_edits_)
		if (flip[e.positive]) changed = true, G[e.prod].second[e.conj] =
			prefix_applied(e.positive) ? e.new_body : e.old_body;
	if (!changed) return;
	compute_nullables();
	set_enabled_productions(opt_.enabled_guards);
}
// A positive conjunct needs an earlier positive conjunct, which gives the
// span and the tree of the production.
template <typename C, typename T>
bool grammar<C, T>::prefix_candidate(size_t p, size_t c) const {
	const lits<C, T>& cj = G[p].second[c];
	if (cj.la != lookahead::none) return false;
	if (cj.neg) return true;
	for (size_t k = 0; k != c; ++k)
		if (!G[p].second[k].neg && G[p].second[k].la == lookahead::none)
			return true;
	return false;
}
template <typename C, typename T>
bool grammar<C, T>::char_class_check(lit<C, T> l, T ch) const
{
	//DBG(std::cout << "char_class_check: " << l.n() << std::endl;)
	auto pit = cc_fns.ps.find(l.n());
	if (pit != cc_fns.ps.end() && pit->second.contains(ch)) return false;
	auto fit = cc_fns.fns.find(l.n());
	return fit == cc_fns.fns.end() || !fit->second(ch);
}
template <typename C, typename T>
size_t grammar<C, T>::add_char_class_production(lit<C, T> l, T ch) {
	// A derived class shares one production per character across guard
	// states and never links it into the enabled-production index.
	if (cc_fns.is_derived(l.n())) {
		auto& by_ch = cc_char_prods_[l.n()];
		if (auto it = by_ch.find(ch); it != by_ch.end())
			return cc_fns.ps[l.n()][ch] = it->second;
		G.push_back(production{ l, { { { { lit<C, T>{ ch } } } } } });
		size_t idx = G.size() - 1;
		by_ch[ch] = idx, cc_char_prod_ids_.insert(idx);
		return cc_fns.ps[l.n()][ch] = idx;
	}
	G.push_back(production{ l, { { { { lit<C, T>{ ch } } } } } });
	ntsm[G.back().first].insert(G.size() - 1);
	if (l.nt()) {
		if (ntsm_by_nt.size() <= l.n()) ntsm_by_nt.resize(l.n() + 1);
		ntsm_by_nt[l.n()].insert(G.size() - 1);
	}
	return cc_fns.ps[l.n()][ch] = G.size() - 1;
}
template <typename T>
bool cc_expr<T>::operator()(T c) const {
	switch (k) {
	case kind::eq:  return c == ch;
	case kind::fn:  return fn(c);
	case kind::neg: return !sub[0](c);
	case kind::any_of:
		for (const auto& s : sub) if (s(c)) return true;
		return false;
	case kind::all_of:
		for (const auto& s : sub) if (!s(c)) return false;
		return true;
	}
	return false;
}
template <typename T>
size_t cc_expr_node_count(const cc_expr<T>& e) {
	size_t n = 1;
	for (const cc_expr<T>& s : e.sub) n += cc_expr_node_count(s);
	return n;
}
template <typename T>
size_t cc_expr_depth(const cc_expr<T>& e) {
	size_t d = 0;
	for (const cc_expr<T>& s : e.sub) {
		size_t sd = cc_expr_depth(s);
		if (sd > d) d = sd;
	}
	return d + 1;
}
template <typename C, typename T>
std::optional<cc_expr<T>> grammar<C, T>::cc_reject(size_t nt, cc_walk& w,
	const char* reason) const
{
	// Keep the first reason. A cycle is detected on the open rule, and the
	// frames that unwind through it must not replace that reason.
	auto it = w.mark.find(nt);
	if (it == w.mark.end() || it->second != cc_mark::fail) {
		w.mark[nt] = cc_mark::fail;
		w.reason[nt] = reason;
	}
	return std::nullopt;
}
template <typename C, typename T>
std::optional<cc_expr<T>> grammar<C, T>::single_char_rule(size_t nt,
	cc_walk& w) const
{
	if (auto it = w.mark.find(nt); it != w.mark.end()) {
		if (it->second == cc_mark::open)
			return cc_reject(nt, w, "cycle");
		if (it->second == cc_mark::fail) return std::nullopt;
		return w.expr.at(nt);
	}
	if (cc_excluded_nts_.count(nt)) return cc_reject(nt, w, "dynamic");
	// a lookahead consumes no character
	if (lookahead_prods_.contains(nt)) return cc_reject(nt, w, "lookahead");
	if (cc_fns.is_fn(nt) && !cc_fns.is_derived(nt)) { // base classes are leaves
		if (cc_fns.is_eof_fn(nt)) return cc_reject(nt, w, "eof class");
		cc_expr<T> e;
		e.k = cc_expr<T>::kind::fn;
		e.fn = cc_fns.fns.at(nt);
		e.nt = nt;
		return e;
	}
	w.mark[nt] = cc_mark::open;
	if (start.nt() && start.n() == nt)
		return cc_reject(nt, w, "start");
	// A guard-hidden nullable rule is rejected too: a false rejection only.
	if (nullables.find(nt) != nullables.end())
		return cc_reject(nt, w, "nullable");
	if (opt_.dynamic.find(nts.get(nt)) != opt_.dynamic.end())
		return cc_reject(nt, w, "dynamic");
	for (const auto& [dl, m] : dynamic_idx_)
		if (dl.nt() && dl.n() == nt)
			return cc_reject(nt, w, "dynamic");
	std::vector<size_t> ps = enabled_source_prods(nt);
	std::set<std::string> gset;
	for (size_t p : ps)
		if (auto git = grdm.find(p); git != grdm.end())
			gset.insert(guards[git->second]);
	if (ps.empty()) return cc_reject(nt, w, "no production");
	// a class reads a conjunct over its whole span, not over its prefixes
	for (size_t p : ps) {
		if (has_split(p)) return cc_reject(nt, w, "prefix negation");
		for (size_t c = 0; c != G[p].second.size(); ++c)
			if (negation_prefix(p, c))
				return cc_reject(nt, w, "prefix negation");
	}
	static constexpr size_t max_nodes = 256, max_depth = 64;
	cc_expr<T> alts;
	alts.k = cc_expr<T>::kind::any_of;
	for (size_t p : ps) {
		cc_expr<T> conj;
		conj.k = cc_expr<T>::kind::all_of;
		bool positive = false;
		for (const lits<C, T>& cj : G[p].second) {
			if (cj.size() != 1)
				return cc_reject(nt, w, "sequence");
			const lit<C, T>& l = cj[0];
			cc_expr<T> e;
			if (!l.nt()) {
				if (l.is_null())
					return cc_reject(nt, w, "null literal");
				if (is_invalid_terminal(l.t()))
					return cc_reject(nt, w, "eof literal");
				e.k = cc_expr<T>::kind::eq;
				e.ch = l.t();
			} else {
				auto ce = single_char_rule(l.n(), w);
				if (!ce) return cc_reject(nt, w, "inner rule");
				if (auto git = w.guards.find(l.n());
					git != w.guards.end())
						gset.insert(git->second.begin(),
							git->second.end());
				e = std::move(*ce);
			}
			if (cj.neg) {
				cc_expr<T> n;
				n.k = cc_expr<T>::kind::neg;
				n.sub.push_back(std::move(e));
				conj.sub.push_back(std::move(n));
			} else {
				conj.sub.push_back(std::move(e));
				positive = true;
			}
		}
		if (!positive)
			return cc_reject(nt, w, "no positive conjunct");
		w.prod_expr[p] = conj;
		alts.sub.push_back(std::move(conj));
		if (cc_expr_node_count(alts) > max_nodes
				|| cc_expr_depth(alts) > max_depth)
			return cc_reject(nt, w, "too large");
	}
	w.mark[nt] = cc_mark::ok;
	w.expr[nt] = std::move(alts);
	w.guards[nt] = std::move(gset);
	return w.expr.at(nt);
}
template <typename C, typename T>
std::vector<cc_rule_info<T>> grammar<C, T>::derive_char_classes_report() const
{
	cc_walk w;
	// walk every rule that owns a source production
	for (size_t p = 0; p < runtime_base_; ++p)
		if (is_source(p) && G[p].first.nt())
			single_char_rule(G[p].first.n(), w);
	return classify_cc_walk(w);
}
template <typename C, typename T>
std::vector<cc_rule_info<T>> grammar<C, T>::classify_cc_walk(
	const cc_walk& w) const
{
	// which source rule heads use each nonterminal
	std::map<size_t, std::set<size_t>> used_by;
	for (size_t p = 0; p < runtime_base_; ++p) {
		if (!is_source(p) || !G[p].first.nt()) continue;
		if (auto git = grdm.find(p); git != grdm.end()
			&& !opt_.enabled_guards.count(guards[git->second]))
				continue;
		size_t head = G[p].first.n();
		// a lookahead argument is no part of a derived class
		if (lookahead_prods_.contains(head)) continue;
		for (const lits<C, T>& cj : G[p].second)
			for (const lit<C, T>& l : cj)
				if (l.nt()) used_by[l.n()].insert(head);
	}
	std::vector<cc_rule_info<T>> out;
	out.reserve(w.mark.size());
	for (auto& [nt, m] : w.mark) {
		cc_rule_info<T> info;
		info.nt = nt;
		if (m == cc_mark::fail) {
			info.st = cc_rule_info<T>::state::rejected;
			auto rit = w.reason.find(nt);
			if (rit != w.reason.end()) info.reason = rit->second;
		} else {
			cc_expr<T> e = w.expr.at(nt);
			info.fn = [e](T c) { return e(c); };
			if (auto git = w.guards.find(nt); git != w.guards.end())
				info.guards = git->second;
			bool any_user = false, rejected_user = false;
			if (auto uit = used_by.find(nt); uit != used_by.end())
				for (size_t u : uit->second) {
					any_user = true;
					auto mit = w.mark.find(u);
					if (mit != w.mark.end()
						&& mit->second == cc_mark::fail)
							rejected_user = true;
				}
			if (rejected_user)
				info.st = cc_rule_info<T>::state::derived;
			else if (any_user)
				info.st = cc_rule_info<T>::state::inner;
			else
				info.st = cc_rule_info<T>::state::unused;
		}
		out.push_back(std::move(info));
	}
	std::sort(out.begin(), out.end(),
		[](const cc_rule_info<T>& a, const cc_rule_info<T>& b) {
			return a.nt < b.nt;
		});
	return out;
}
template <typename C, typename T>
bool grammar<C, T>::rule_prod_accepts(size_t p, T ch) const {
	auto it = cc_prod_exprs_.find(p);
	return it != cc_prod_exprs_.end() && it->second(ch);
}
template <typename C, typename T>
std::vector<size_t> grammar<C, T>::enabled_source_prods(size_t nt) const {
	if (auto it = cc_source_prods_.find(nt); it != cc_source_prods_.end())
		return it->second;
	return {};
}
template <typename C, typename T>
bool grammar<C, T>::uses_derived_recipe(size_t nt) const {
	return opt_.derive_char_classes
		&& (cc_fns.is_derived(nt) || cc_inner_nts_.count(nt));
}
template <typename C, typename T>
bool grammar<C, T>::cc_lit_accepts(const lit<C, T>& l, T ch) const {
	if (!l.nt()) return !l.is_null() && l.t() == ch;
	size_t n = l.n();
	if (cc_fns.is_lookahead_fn(n)) return false;
	if (cc_fns.is_fn(n) && !cc_fns.is_derived(n))
		return !cc_fns.is_eof_fn(n) && cc_fns.fns.at(n)(ch);
	for (size_t p : enabled_source_prods(n))
		if (rule_prod_accepts(p, ch)) return true;
	return false;
}
template <typename C, typename T>
std::optional<std::pair<lits<C, T>, terminal_string<T>>>
	grammar<C, T>::dynamic_terminals(const std::basic_string<C>& value)
{
	std::pair<lits<C, T>, terminal_string<T>> r;
	auto& [a, terminals] = r;
	terminals.reserve(value.size());
	if constexpr (std::is_same_v<C, char> && std::is_same_v<T, char32_t>) {
		const auto* s = reinterpret_cast<const utf8char*>(value.data());
		for (size_t i = 0, n; i < value.size(); i += n) {
			char32_t ch;
			n = peek_codepoint(s + i, value.size() - i, ch);
			if (n == 0 || n == static_cast<size_t>(-1))
				return std::nullopt;
			terminals.push_back(ch);
		}
		for (char32_t ch : terminals) a.emplace_back(ch);
	} else for (const C& c : value)
		a.emplace_back(c), terminals.push_back(static_cast<T>(c));
	return r;
}
template <typename C, typename T>
std::optional<size_t> grammar<C, T>::add_dynamic_production_from(
	const lit<C, T>& l, const std::basic_string<C>& value,
	idni::diagnostics::report* diag)
{
	auto r = try_add_dynamic_production_from(l, value);
	if (!r.has_value()) {
		if (diag) diag->append(std::move(r).report());
		return std::nullopt;
	}
	return r->prod;
}
template <typename C, typename T>
idni::diagnostics::result<typename grammar<C, T>::dynamic_add>
	grammar<C, T>::try_add_dynamic_production_from(
	const lit<C, T>& l, const std::basic_string<C>& value)
{
	using reason = typename dynamic_add::reason;
	idni::diagnostics::result<dynamic_add> r;
	// an empty value would make l nullable, which needs the full
	// compute_nullables() this method skips; use add_dynamic for that.
	if (value.empty()) return r.with_value(dynamic_add{ reason::empty, {} });
	std::pair<size_t, size_t> pc =
		active_grow_.second != static_cast<size_t>(-1)
			? active_grow_
			: std::make_pair(static_cast<size_t>(-1), l.n());
	auto& idx_for_l = dynamic_idx_[l];
	if (auto it = idx_for_l.find(value); it != idx_for_l.end()) {
		size_t idx = it->second;
		auto& e = dynamic_[idx];
		if (e.st == dynamic_entry::state::host ||
			e.st == dynamic_entry::state::committed)
			return r.with_value(dynamic_add{ reason::live, {} });
		if (e.st == dynamic_entry::state::pending) {
			// already pending, maybe from another parent: tag this pair
			// too, so whichever registered parent completes first still
			// confirms it
			e.grown_by.insert(pc);
			return r.with_value(dynamic_add{ reason::added, idx });
		}
		// retired: re-link its old index instead of appending a new one
		e.st = dynamic_entry::state::pending;
		e.grown_by = { pc }, e.confirmed = false;
		link(idx);
		pending_.push_back(idx);
		return r.with_value(dynamic_add{ reason::added, idx });
	}
	auto body = dynamic_terminals(value);
	if (!body)
		return r.with_error(idni::diagnostics::code::invalid_argument,
			idni::parser_strings::messages::dynamic_invalid_utf8,
			{{ idni::parser_strings::label::name,
				to_std_string(nts.get(l.n())) }});
	auto& [a, terminals] = *body;
	G.push_back(production{ l, { a } });
	size_t idx = G.size() - 1;
	// terminals are kept alongside value so confirm_dynamic can match
	// against what input::get_terminals resolves a span to
	dynamic_[idx] = dynamic_entry{ dynamic_entry::state::pending, l, value,
		std::move(terminals), { pc }, false };
	idx_for_l[value] = idx;
	link(idx);
	pending_.push_back(idx);
	// compute_nullables() is skipped: the new production holds a
	// non-null terminal, so all_nulls() rejects it and l's nullability
	// is unchanged.
	return r.with_value(dynamic_add{ reason::added, idx });
}
template <typename C, typename T>
bool grammar<C, T>::commit_dynamic(dynamic_context<C>& ctx) {
	bool any_confirmed = false;
	std::set<size_t> invalid_heads;
	for (size_t idx : pending_) {
		auto& e = dynamic_[idx];
		if (e.confirmed) {
			e.st = dynamic_entry::state::committed; // stays linked already
			ctx.values[e.l.n()].insert(e.value);
			any_confirmed = true;
			if constexpr (!std::is_same_v<C, char>
				&& terminal_traits<T>::has_invalid_value)
				if (e.l.nt() && std::any_of(e.terminals.begin(),
					e.terminals.end(),
					[](T t) { return is_invalid_terminal(t); }))
						invalid_heads.insert(e.l.n());
		} else retire(idx);
		e.grown_by.clear(), e.confirmed = false;
	}
	pending_.clear();
	// a committed value stays for each later parse, as a host value does
	for (size_t n : invalid_heads)
		note_suffix_reach(n), drop_negation_prefixes_of(n);
	return any_confirmed;
}
template <typename C, typename T>
void grammar<C, T>::rollback_dynamic() {
	for (size_t idx : pending_) {
		retire(idx);
		auto& e = dynamic_[idx];
		e.grown_by.clear(), e.confirmed = false;
	}
	pending_.clear();
}
template <typename C, typename T>
idni::diagnostics::result<void> grammar<C, T>::sync_dynamic_context(
	const dynamic_context<C>& ctx)
{
	idni::diagnostics::result<void> r;
	// every nonterminal dynamic_idx_ or ctx currently has an opinion about
	std::set<size_t> nids;
	for (const auto& [l, m] : dynamic_idx_) nids.insert(l.n());
	for (const auto& [nid, s] : ctx.values) nids.insert(nid);
	static const std::set<std::basic_string<C>> no_values{};
	for (size_t nid : nids) {
		lit<C, T> l = nt(nid);
		auto cit = ctx.values.find(nid);
		const auto& target = cit != ctx.values.end() ? cit->second
								: no_values;
		auto& idx_for_l = dynamic_idx_[l];
		// retire every committed value absent from ctx
		for (const auto& [value, idx] : idx_for_l) {
			if (dynamic_[idx].st != dynamic_entry::state::committed)
				continue;
			if (!target.count(value)) retire(idx);
		}
		// (re)link every ctx value not already live
		for (const auto& value : target) {
			if (value.empty()) continue;
			if (auto it = idx_for_l.find(value); it != idx_for_l.end()) {
				auto& e = dynamic_[it->second];
				if (e.st == dynamic_entry::state::host ||
					e.st == dynamic_entry::state::committed)
					continue;
				if (e.st == dynamic_entry::state::pending)
					unpend(it->second);
				e.st = dynamic_entry::state::committed;
				e.grown_by.clear(), e.confirmed = false;
				link(it->second);
				continue;
			}
			if (!add_committed_dynamic(l, value)) r.report().error(
				idni::diagnostics::code::invalid_argument,
				idni::parser_strings::messages::dynamic_invalid_utf8,
				{{ idni::parser_strings::label::name,
					to_std_string(nts.get(nid)) }});
		}
	}
	return r;
}
template <typename C, typename T>
bool grammar<C, T>::add_committed_dynamic(const lit<C, T>& l,
	const std::basic_string<C>& value)
{
	auto& idx_for_l = dynamic_idx_[l];
	if (idx_for_l.contains(value)) return true;
	auto body = dynamic_terminals(value);
	if (!body) return false;
	auto& [a, terminals] = *body;
	G.emplace_back(l, std::vector<lits<C, T>>{ a });
	size_t idx = G.size() - 1;
	dynamic_[idx] = dynamic_entry{ dynamic_entry::state::committed,
		l, value, std::move(terminals), {}, false };
	idx_for_l[value] = idx;
	link(idx);
	return true;
}
template <typename C, typename T>
typename grammar<C, T>::kept_dynamic grammar<C, T>::clear_runtime() {
	kept_dynamic kept;
	const size_t base = runtime_base_;
	for (auto it = dynamic_.lower_bound(base); it != dynamic_.end();
		it = dynamic_.erase(it))
			if (it->second.st == dynamic_entry::state::committed)
				kept.emplace_back(it->second.l, it->second.value);
	auto cut = [base](const auto& e) { return e.second >= base; };
	for (auto& [l, idx_for_l] : dynamic_idx_) std::erase_if(idx_for_l, cut);
	std::erase_if(pending_, [base](size_t p) { return p >= base; });
	linked_.erase(linked_.lower_bound(base), linked_.end());
	// the indices cut here are given to other productions
	kept_tables_.clear(), numbers_.clear(), regular_.clear();
	auto cut_ids = [base](std::set<size_t>& s) {
		s.erase(s.lower_bound(base), s.end());
	};
	for (auto& [l, ids] : ntsm) cut_ids(ids);
	for (auto& ids : ntsm_by_nt) cut_ids(ids);
	cut_ids(cc_char_prod_ids_);
	std::erase_if(regular_leaf_prods_, cut);
	cut_ids(regular_leaf_prod_ids_);
	for (auto& [n, by_ch] : cc_fns.ps) std::erase_if(by_ch, cut);
	for (auto& [n, by_ch] : cc_char_prods_) std::erase_if(by_ch, cut);
	for (auto& [n, states] : cc_ps_states_)
		for (auto& [grds, by_ch] : states) std::erase_if(by_ch, cut);
	cc_prod_exprs_.erase(cc_prod_exprs_.lower_bound(base),
		cc_prod_exprs_.end());
	G.erase(G.begin() + static_cast<std::ptrdiff_t>(base), G.end());
	return kept;
}
template <typename C, typename T>
void grammar<C, T>::confirm_dynamic(size_t parent, const lit<C, T>& l,
	const terminal_string<T>& value)
{
	for (size_t idx : pending_) {
		auto& e = dynamic_[idx];
		if (e.terminals == value && (e.grown_by.count({ parent, l.n() }) ||
			e.grown_by.count({ static_cast<size_t>(-1), l.n() })))
			e.confirmed = true;
	}
}
template <typename C, typename T>
bool grammar<C, T>::is_retired(size_t idx) const {
	auto it = dynamic_.find(idx);
	return it != dynamic_.end() &&
		it->second.st == dynamic_entry::state::retired;
}
template <typename C, typename T>
void grammar<C, T>::link(size_t idx) {
	auto& l = dynamic_[idx].l;
	// A new dynamic head can change every set that depends on it.
	auto unread = [&](const first_set_table& first) {
		return l.nt() && !first.empty() && (l.n() >= first.size()
			|| !first[l.n()].unknown); };
	// a dynamic production has no guard, so it is linked in every guard set
	auto in = [&](auto& by_lit, auto& by_nt) {
		by_lit[l].insert(idx);
		// predict() reads by_nt instead of by_lit
		if (!l.nt()) return;
		if (by_nt.size() <= l.n()) by_nt.resize(l.n() + 1);
		by_nt[l.n()].insert(idx);
	};
	std::erase_if(kept_tables_, [&](const auto& x) {
		return unread(std::get<first_set_table>(x.second)); });
	if (unread(first_sets_)) first_sets_.clear();
	in(ntsm, ntsm_by_nt);
	for (auto& [grds, t] : kept_tables_)
		in(std::get<decltype(ntsm)>(t), std::get<decltype(ntsm_by_nt)>(t));
	linked_.insert(idx), unnumbered_ = true;
}
template <typename C, typename T>
void grammar<C, T>::retire(size_t idx) {
	auto& e = dynamic_[idx];
	auto out = [&](auto& by_lit, auto& by_nt) {
		if (auto it = by_lit.find(e.l); it != by_lit.end())
			it->second.erase(idx);
		if (e.l.nt() && e.l.n() < by_nt.size()) by_nt[e.l.n()].erase(idx);
	};
	out(ntsm, ntsm_by_nt);
	for (auto& [grds, t] : kept_tables_)
		out(std::get<decltype(ntsm)>(t), std::get<decltype(ntsm_by_nt)>(t));
	e.st = dynamic_entry::state::retired;
	linked_.erase(idx), unnumbered_ = true;
}
template <typename C, typename T>
void grammar<C, T>::number_state() const {
	unnumbered_ = false;
	const auto state = std::pair{ tables_guards_, linked_ };
	auto it = numbers_.find(state);
	if (it == numbers_.end()) {
		if (numbers_.size() >= most_kept_tables)
			numbers_.clear(), regular_.clear();
		it = numbers_.emplace(state, ++last_change_).first;
	}
	changes_ = it->second;
}
template <typename C, typename T>
void grammar<C, T>::unpend(size_t idx) {
	std::erase(pending_, idx);
}
template <typename C, typename T>
size_t grammar<C, T>::get_char_class_production(lit<C, T> l, T ch) {
	//DBG(std::cout << "get_char_class_prod: " << l.n() << std::endl;)
	auto& x = cc_fns.ps[l.n()];
	auto it = x.find(ch);
	if (it == x.end()) {
		if (!cc_fns.fns[l.n()](ch)) return//std::cout<<"\n   fn fail\n",
			static_cast<size_t>(-1);
		return add_char_class_production(l, ch);
	} else return it->second;
}
template <typename C, typename T>
const std::set<size_t>& grammar<C, T>::prod_ids_of_literal(const lit<C, T>& l)
	const
{
	static std::set<size_t> empty{};
	if (l.nt()) return l.n() < ntsm_by_nt.size() ? ntsm_by_nt[l.n()]
							: empty;
	if (!ntsm.contains(l)) return empty;
	return ntsm.at(l);
}
template <typename C, typename T>
bool grammar<C, T>::start_has_negation_only(const lit<C, T>& start) const {
	if (!start.nt()) return false;
	sync_negation_only();
	auto [it, fresh] = negation_only_.try_emplace(start.n(), false);
	if (!fresh) return it->second;
	for (size_t p : prod_ids_of_literal(start)) {
		const auto& cs = G[p].second;
		if (!cs.empty() && std::all_of(cs.begin(), cs.end(),
			[](const lits<C, T>& c) { return c.neg; }))
			return it->second = true;
	}
	return false;
}
template <typename C, typename T>
void grammar<C, T>::sync_negation_only() const {
	if (negation_only_changes_ == changes()) return;
	negation_only_.clear(), negation_only_checks_.clear();
	negation_only_changes_ = changes_;
}
template <typename C, typename T>
const typename grammar<C, T>::negation_only_check&
	grammar<C, T>::negation_only_of(const lit<C, T>& start) const
{
	static const negation_only_check none{};
	if (!start.nt()) return none;
	sync_negation_only();
	auto [it, fresh] = negation_only_checks_.try_emplace(start.n());
	negation_only_check& r = it->second;
	if (!fresh) return r;
	std::set<size_t> seen{ start.n() };
	std::vector<size_t> todo{ start.n() };
	bool start_used = false;
	while (!todo.empty()) {
		const size_t h = todo.back();
		todo.pop_back();
		for (size_t p : prod_ids_of_literal(nt(h))) {
			const auto& cs = G[p].second;
			if (h != start.n() && !cs.empty() && std::all_of(cs.begin(),
				cs.end(), [](const lits<C, T>& c) { return c.neg; }))
				r.heads.insert(h);
			for (const lits<C, T>& c : cs) for (const lit<C, T>& l : c) {
				if (!l.nt()) continue;
				start_used = start_used || l.n() == start.n();
				if (seen.insert(l.n()).second) todo.push_back(l.n());
			}
		}
	}
	// a use below the start gives the start a span shorter than the input
	if (start_used && start_has_negation_only(start))
		r.heads.insert(start.n());
	if (!r.heads.empty())
		r.rep.error(idni::diagnostics::code::invalid_argument,
			idni::parser_strings::messages::negation_only_below_start,
			{{ idni::parser_strings::label::name,
				nonterminal_name_list(r.heads) }});
	return r;
}
template <typename C, typename T>
const std::set<size_t>& grammar<C, T>::negation_only_errors(
	const lit<C, T>& start) const
{
	return negation_only_of(start).heads;
}
template <typename C, typename T>
const idni::diagnostics::report& grammar<C, T>::negation_only_report(
	const lit<C, T>& start) const
{
	return negation_only_of(start).rep;
}
template <typename C, typename T>
const lit<C, T>& grammar<C, T>::start_literal() const { return start; }
template <typename C, typename T>
bool grammar<C, T>::api_target(size_t nt,
	const std::set<std::string>& dynamic) const
{
	for (size_t p = 0; p < runtime_base_; ++p)
		if (is_source(p) && !negation_prods_.contains(p)
			&& G[p].first.nt() && G[p].first.n() == nt) return true;
	return dynamic.contains(to_std_string(nts.get(nt)));
}
template <typename C, typename T>
void grammar<C, T>::set_api_place(size_t nt, size_t line, size_t col) {
	if (auto it = opt_.api.find(nt); it != opt_.api.end())
		it->second.place = std::pair{ line, col };
}
template <typename C, typename T>
bool grammar<C, T>::is_cc_fn(const size_t& p) const {
	return nt_kinds(p) & cc_kind;
}
template <typename C, typename T>
bool grammar<C, T>::is_eof_fn(const size_t& p) const {
	return cc_fns.is_eof_fn(p);
}
template <typename C, typename T>
bool grammar<C, T>::is_lookahead_fn(size_t n) const {
	return nt_kinds(n) & lookahead_kind;
}
template <typename C, typename T>
uint8_t grammar<C, T>::nt_kinds(size_t n) const {
	if (n < nt_kinds_.size()) return nt_kinds_[n];
	// a nonterminal added after the last rebuild, or a rebuild under way
	return static_cast<uint8_t>((cc_fns.is_fn(n) ? cc_kind : 0)
		| (cc_fns.is_lookahead_fn(n) ? lookahead_kind : 0)
		| (long_lookaheads_.contains(n) ? long_lookahead_kind : 0)
		| (lookahead_rejects_.contains(n) ? rejected_lookahead_kind : 0)
		| (cc_fns.is_eof_fn(n) ? eof_kind : 0));
}
template <typename C, typename T>
void grammar<C, T>::compute_nt_kinds() {
	std::vector<uint8_t> kinds(nts.size(), 0);
	auto mark = [&kinds](size_t n, nt_kind k) {
		if (n < kinds.size())
			kinds[n] = static_cast<uint8_t>(kinds[n] | k);
	};
	for (const auto& [n, fn] : cc_fns.fns) mark(n, cc_kind);
	for (const auto& [n, k] : cc_fns.lookaheads) mark(n, lookahead_kind);
	for (const auto& [n, r] : long_lookaheads_) mark(n, long_lookahead_kind);
	for (const auto& [n, why] : lookahead_rejects_)
		mark(n, rejected_lookahead_kind);
	mark(cc_fns.eof_fn, eof_kind);
	nt_kinds_ = std::move(kinds);
}
template <typename C, typename T>
bool grammar<C, T>::lookahead_holds(size_t n, T ch, bool at_end, T prev,
	bool at_start) const
{
	const lookahead k = cc_fns.lookaheads.at(n);
	const bool back = k == lookahead::behind || k == lookahead::not_behind;
	const bool in = back ? !at_start && cc_fns.fns.at(n)(prev)
		: !at_end && cc_fns.fns.at(n)(ch);
	return k == lookahead::ahead || k == lookahead::behind ? in : !in;
}
template <typename C, typename T>
size_t grammar<C, T>::lookahead_production(size_t n) const {
	return lookahead_prods_.at(n).second;
}
template <typename C, typename T>
bool grammar<C, T>::all_nulls(const lits<C, T>& a) const {
	for (size_t k = 0; k != a.size(); ++k)
		if ((!a[k].nt() && !a[k].is_null()) || (a[k].nt() &&
			nullables.find(a[k].n()) == nullables.end()))
				return false;
	return true;
}
template <typename C, typename T>
bool grammar<C, T>::all_conjuncts_null(const std::vector<lits<C, T>>& cs)
	const
{
	for (const lits<C, T>& a : cs)
		if (all_nulls(a) == a.neg) return false;
	return true;
}
// The well-founded semantics: the heads that can match empty read each
// negation against the heads that surely match empty, and the reverse,
// until the sure set stops growing. A loop with no negation stays false.
template <typename C, typename T>
std::vector<typename grammar<C, T>::empty_value> grammar<C, T>::empty_values(
	const std::vector<size_t>& prods) const
{
	size_t nn = nts.size();
	for (size_t p : prods) {
		nn = std::max(nn, G[p].first.n() + 1);
		for (const auto& conj : G[p].second) for (const auto& l : conj)
			if (l.nt()) nn = std::max(nn, l.n() + 1);
	}
	auto empty = [](const lits<C, T>& s, const std::vector<bool>& set) {
		for (const auto& l : s)
			if (l.nt() ? !set[l.n()] : !l.is_null()) return false;
		return true;
	};
	auto least = [&](const std::vector<bool>& other) {
		std::vector<bool> set(nn, false);
		for (bool changed = true; changed; ) {
			changed = false;
			for (size_t p : prods) {
				const auto& [head, conjs] = G[p];
				if (set[head.n()]) continue;
				bool all = true;
				for (const auto& conj : conjs)
					if (conj.neg ? empty(conj, other)
						: !empty(conj, set)) { all = false; break; }
				if (all) set[head.n()] = changed = true;
			}
		}
		return set;
	};
	std::vector<bool> sure(nn, false), possible;
	for (;;) {
		possible = least(sure);
		std::vector<bool> next = least(possible);
		if (next == sure) break;
		sure = std::move(next);
	}
	std::vector<empty_value> v(nn, empty_value::no);
	for (size_t x = 0; x != nn; ++x)
		if (sure[x]) v[x] = empty_value::yes;
		else if (possible[x]) v[x] = empty_value::unknown;
	return v;
}
template <typename C, typename T>
void grammar<C, T>::compute_nullables() {
	std::vector<size_t> all(G.size());
	std::iota(all.begin(), all.end(), size_t{ 0 });
	const auto v = empty_values(all);
	nullables.clear();
	for (size_t x = 0; x != v.size(); ++x)
		if (v[x] == empty_value::yes) nullables.insert(x);
}
// A negated conjunct counts as possible, so the set is an upper bound
// that the parser checks at a position.
template <typename C, typename T>
void grammar<C, T>::compute_lookaround_nullables() {
	lookaround_nullables_.clear();
	lookaround_components_.clear();
	lookaround_component_members_.clear();
	if (lookahead_prods_.empty()) return;
	auto empty = [this](const lit<C, T>& l) {
		if (!l.nt()) return l.is_null();
		return nullables.contains(l.n())
			|| lookahead_prods_.contains(l.n())
			|| lookaround_nullables_.contains(l.n());
	};
	for (bool changed = true; changed; ) {
		changed = false;
		for (const auto& [head, ps] : ntsm) {
			if (!head.nt() || nullables.contains(head.n())
				|| lookaround_nullables_.contains(head.n())) continue;
			for (size_t p : ps) {
				bool all = true;
				for (const auto& conj : G[p].second) {
					if (conj.neg) continue;
					for (const auto& l : conj)
						if (!empty(l)) { all = false; break; }
					if (!all) break;
				}
				if (!all) continue;
				lookaround_nullables_.insert(head.n()), changed = true;
				break;
			}
		}
	}
	// a lookaround class itself completes in the parser loop
	for (const auto& [n, src] : lookahead_prods_)
		lookaround_nullables_.erase(n);
	std::vector<std::vector<graph_edge>> out(nts.size());
	for (size_t n : lookaround_nullables_)
		for (size_t p : prod_ids_of_literal(nt(n)))
			for (const auto& conj : G[p].second)
				for (const auto& l : conj)
					if (l.nt() && lookaround_nullables_.contains(l.n()))
						out[n].push_back({ l.n(), conj.neg });
	lookaround_components_ = components(out);
	lookaround_component_members_.resize(nts.size());
	for (size_t n : lookaround_nullables_)
		lookaround_component_members_[lookaround_components_[n]].push_back(n);
}
template <typename C, typename T>
size_t grammar<C, T>::first_char_index(T ch) {
	if constexpr (std::is_same_v<T, char>)
		return static_cast<unsigned char>(ch);
	else if constexpr (std::is_same_v<T, char32_t>)
		return ch < 256 ? static_cast<size_t>(ch) : SIZE_MAX;
	else return SIZE_MAX;
}
template <typename C, typename T>
typename grammar<C, T>::first_set grammar<C, T>::first_set_of(
	const lit<C, T>& l, const first_set_table& sets) const
{
	first_set r;
	if (l.is_null()) { r.can_be_empty = true; return r; }
	if (l.nt() && l.n() < sets.size()) return sets[l.n()];
	if (!l.nt()) {
		size_t k = first_char_index(l.t());
		if (k != SIZE_MAX) { r.chars[k] = true; return r; }
	}
	r.chars.set(), r.unknown = true, r.can_be_empty = l.nt();
	return r;
}
template <typename C, typename T>
typename grammar<C, T>::first_set grammar<C, T>::first_set_of(
	const lits<C, T>& seq, const first_set_table& sets) const
{
	first_set s;
	s.can_be_empty = true;
	for (const auto& l : seq) {
		auto f = first_set_of(l, sets);
		s.chars |= f.chars;
		s.unknown |= f.unknown;
		if (!f.can_be_empty) { s.can_be_empty = false; break; }
	}
	return s;
}
template <typename C, typename T>
typename grammar<C, T>::first_set grammar<C, T>::production_first_set(size_t p,
	first_join join, const first_set_table& sets) const
{
	first_set s;
	s.can_be_empty = true;
	if (join == first_join::any) {
		for (const auto& conj : G[p].second) {
			auto f = first_set_of(conj, sets);
			s.chars |= f.chars;
			s.unknown |= f.unknown;
			// only a complete match is empty, so each positive one decides
			if (!conj.neg) s.can_be_empty &= f.can_be_empty;
		}
		return s;
	}
	s.chars.set();
	s.unknown = true;
	for (const auto& conj : G[p].second) {
		// Negation cannot narrow a positive partner's first set.
		if (conj.neg) continue;
		auto f = first_set_of(conj, sets);
		s.chars &= f.chars;
		s.can_be_empty &= f.can_be_empty;
		s.unknown &= f.unknown;
	}
	return s;
}
template <typename C, typename T>
std::vector<bool> grammar<C, T>::initialize_first_sets(first_set_table& sets)
	const
{
	sets.assign(nts.size(), first_set{});
	std::vector<bool> fixed(nts.size(), false);
	for (size_t n = 0; n != nts.size(); ++n) {
		auto& s = sets[n];
		s.can_be_empty = nullables.contains(n)
			|| lookaround_nullables_.contains(n);
		if (!is_cc_fn(n)) continue;
		fixed[n] = true;
		if (is_eof_fn(n) || is_lookahead_fn(n)) {
			s.can_be_empty = true;
			continue;
		}
		if constexpr (std::is_same_v<T, char>
			|| std::is_same_v<T, char32_t>) {
			for (size_t k = 0; k != 256; ++k)
				s.chars[k] = cc_fns.fns.at(n)(static_cast<T>(k));
		} else s.chars.set(), s.unknown = true;
	}
	auto unknown = [&](size_t n) {
		if (n >= sets.size()) return;
		sets[n].chars.set(), sets[n].unknown = true;
		fixed[n] = true;
	};
	for (const auto& [name, values] : opt_.dynamic)
		if (auto n = nts.find(name)) unknown(*n);
	for (const auto& [l, values] : dynamic_idx_) unknown(l.n());
	for (size_t n : cc_excluded_nts_) unknown(n);
	// a suffix test stands for its free head too, which starts anywhere
	for (const suffix_test& t : suffix_list_) unknown(t.probe);
	return fixed;
}
template <typename C, typename T>
typename grammar<C, T>::first_set_table grammar<C, T>::make_first_sets(
	first_join join) const
{
	first_set_table sets;
	const auto fixed = initialize_first_sets(sets);
	for (bool changed = true; changed; ) {
		changed = false;
		for (const auto& [head, ps] : ntsm) {
			if (!head.nt() || fixed[head.n()]) continue;
			auto& s = sets[head.n()];
			first_set next = s;
			for (size_t p : ps) {
				auto f = production_first_set(p, join, sets);
				next.chars |= f.chars;
				next.can_be_empty |= f.can_be_empty;
				next.unknown |= f.unknown;
			}
			if (next != s) s = next, changed = true;
		}
	}
	return sets;
}
template <typename C, typename T>
bool grammar<C, T>::lookaround_nullable(size_t n) const {
	return lookaround_nullables_.contains(n);
}
template <typename C, typename T>
std::string grammar<C, T>::lookaround_argument(size_t n) const {
	// a terminal prints as a quoted TGF terminal
	auto text = [this](const lit<C, T>& l) {
		if (l.is_null()) return std::string("null");
		if (l.nt() && is_icase_literal(l.n())) return icase_form(l.n());
		// a range class has no production, so it prints by its bounds
		if (l.nt()) if (auto it = cc_fns.ranges.find(l.n());
			it != cc_fns.ranges.end())
				return lit<C, T>(it->second.first).to_std_string()
					+ ".." + lit<C, T>(it->second.second)
						.to_std_string();
		return l.to_std_string();
	};
	const lit<C, T>& a = G[lookahead_prods_.at(n).second].second[0][0];
	// the reader puts a group into a helper, so print its choices
	if (!a.nt() || cc_fns.is_range(a.n()) || is_icase_literal(a.n())
		|| !a.to_std_string().starts_with("__E_")) return text(a);
	std::string s;
	for (size_t p : enabled_source_prods(a.n())) {
		std::string alt;
		for (const lit<C, T>& l : G[p].second[0])
			alt += (alt.empty() ? "" : " ") + text(l);
		s += (s.empty() ? "" : " | ") + alt;
	}
	return "(" + s + ")";
}
template <typename C, typename T>
std::string grammar<C, T>::lookaround_form(size_t n) const {
	return lookaround_op(cc_fns.lookaheads.at(n)) + lookaround_argument(n);
}
template <typename C, typename T>
std::string grammar<C, T>::lookaround_words(size_t n) const {
	static constexpr std::array<const char*, 5> op{ "", "next is ",
		"next is not ", "previous is ", "previous is not " };
	return op[static_cast<size_t>(cc_fns.lookaheads.at(n))]
		+ lookaround_argument(n);
}
// The loader names the rule of 'a'/i __E_icase_a, and the rule of "a1"/i
// __E_icase_0061_0031, so the name holds the folded text.
template <typename C, typename T>
bool grammar<C, T>::is_icase_literal(size_t n) const {
	return to_std_string(nts.get(n)).starts_with("__E_icase_");
}
template <typename C, typename T>
std::string grammar<C, T>::icase_form(size_t n) const {
	const std::string name = to_std_string(nts.get(n));
	const std::string rest = name.substr(10);
	if (rest.size() == 1) return lit<C, T>(static_cast<T>(rest[0]))
		.to_std_string() + "/i";
	std::u32string cps;
	for (size_t i = 0; i < rest.size(); i += 5) {
		uint32_t cp = 0;
		const char* b = rest.data() + i;
		const char* e = rest.data() + std::min(i + 4, rest.size());
		if (std::from_chars(b, e, cp, 16).ptr != e) return name;
		cps.push_back(static_cast<char32_t>(cp));
	}
	std::string body;
	if constexpr (std::is_same_v<T, char>)
		body = idni::escapes::encode(std::string(cps.begin(),
			cps.end()), idni::escapes::tgf_string);
	else if constexpr (std::is_same_v<T, char32_t>)
		body = idni::escapes::encode(cps, idni::escapes::tgf_string);
	else return name;
	return "\"" + body + "\"/i";
}
template <typename C, typename T>
const idni::diagnostics::report& grammar<C, T>::negation_cycles() const {
	return cycle_report_;
}
template <typename C, typename T>
std::string grammar<C, T>::nonterminal_name_list(
	const std::set<size_t>& ids) const
{
	// the names tgf makes for a group start with two underscores
	std::set<std::string> names, helpers;
	for (size_t v : ids) {
		std::string name = to_std_string(nts.get(v));
		(name.starts_with("__") ? helpers : names).insert(name);
	}
	std::string list;
	for (const auto& name : names.empty() ? helpers : names)
		list += (list.empty() ? "" : ", ") + name;
	return list;
}
template <typename C, typename T>
void grammar<C, T>::check_negation_cycles() {
	cycle_report_ = {};
	std::vector<size_t> enabled;
	for (const auto& [head, ps] : ntsm)
		enabled.insert(enabled.end(), ps.begin(), ps.end());
	size_t nn = 0;
	for (size_t p : enabled) {
		const auto& [head, conjs] = G[p];
		nn = std::max(nn, head.n() + 1);
		for (const auto& conj : conjs) for (const auto& l : conj)
			if (l.nt()) nn = std::max(nn, l.n() + 1);
	}
	const auto empty = empty_values(enabled);
	nn = std::max(nn, empty.size());
	// a lookaround matches the empty span at some positions
	auto can_be_empty = [&](const lit<C, T>& l) {
		if (!l.nt()) return l.is_null();
		return empty[l.n()] != empty_value::no
			|| lookahead_prods_.contains(l.n())
			|| lookaround_nullables_.contains(l.n());
	};
	std::set<size_t> unknown_ids;
	auto unknown = [&](size_t v) {
		return empty[v] == empty_value::unknown;
	};
	for (size_t v = 0; v != nn; ++v)
		if (unknown(v)) unknown_ids.insert(v);
	if (!unknown_ids.empty())
		cycle_report_.error(idni::diagnostics::code::invalid_argument,
			idni::parser_strings::messages::negation_cycle_empty,
			{{ idni::parser_strings::label::name,
				nonterminal_name_list(unknown_ids) }});
	std::vector<std::vector<graph_edge>> out(nn);
	for (size_t p : enabled)
		for (const auto& conj : G[p].second)
			for (size_t k = 0; k != conj.size(); ++k) {
				if (!conj[k].nt()) continue;
				bool span = true;
				for (size_t i = 0; i != conj.size(); ++i)
					if (i != k && !can_be_empty(conj[i])) span = false;
				if (!span) continue;
				out[G[p].first.n()].push_back({ conj[k].n(), conj.neg });
			}
	const std::vector<size_t> comp = components(out);
	std::vector<bool> cyclic = negated_cycles(out, comp);
	std::vector<std::set<size_t>> members(cyclic.size());
	for (size_t v = 0; v != nn; ++v) {
		if (comp[v] >= members.size()) continue;
		members[comp[v]].insert(v);
	}
	// the error of the empty string already names its cycle
	for (size_t v : unknown_ids)
		if (comp[v] < cyclic.size()) cyclic[comp[v]] = false;
	for (size_t c = 0; c != cyclic.size(); ++c) {
		if (!cyclic[c]) continue;
		// the parser reports the cycle that an input reaches
		cycle_report_.warning(
			idni::parser_strings::messages::negation_cycle_possible,
			{{ idni::parser_strings::label::name,
				nonterminal_name_list(members[c]) }});
	}
}
template <typename C, typename T>
void grammar<C, T>::check_above_ranges(idni::diagnostics::report& diag) const
{
	if constexpr (terminal_traits<T>::has_invalid_value) {
		using idni::parser_strings::label;
		const T lo = static_cast<T>(char_class_range_limit<T>() + 1),
			hi = static_cast<T>(terminal_traits<T>::invalid_value() - 1);
		auto warn = [&](std::string_view msg, size_t n, const std::string& v) {
			diag.warning(msg, {{ label::name, to_std_string(nts.get(n)) },
				{ label::value, v }});
		};
		auto text = [](T c) {
			return detail::code_point_text(static_cast<char32_t>(c));
		};
		for (const auto& [n, rs] : cc_fns.above_ranges) {
			auto fn = cc_fns.fns.find(n);
			if (fn == cc_fns.fns.end()) continue;
			using idni::parser_strings::messages;
			for (const auto& [a, b] : rs) {
				const std::string range = text(a) + ".." + text(b);
				if (a > b) warn(messages::char_class_hint_reversed, n, range);
				if (a < lo || b < lo)
					warn(messages::char_class_hint_below, n, range);
				if (std::max(a, b) > hi)
					warn(messages::char_class_hint_invalid, n, range);
			}
			std::set<T> probes{ lo, hi };
			for (const auto& [a, b] : rs) for (T c : { a, b })
				if (lo <= c && c <= hi) probes.insert(c);
			for (T c : probes) {
				bool in = false;
				for (const auto& [a, b] : rs) in = in || (a <= c && c <= b);
				if (fn->second(c) != in)
					warn(messages::char_class_above_differs, n, text(c));
			}
		}
	} else (void)diag;
}
template <typename C, typename T>
lit<C, T> grammar<C, T>::nt(size_t n) const { return lit<C, T>(n, &nts); }
template <typename C, typename T>
lit<C, T> grammar<C, T>::nt(const std::basic_string<C>& s) {
	return nt(nts.get(s));
}
template <typename C, typename T>
lit<C, T> grammar<C, T>::ambiguity_nt() const {
	const auto n = nts.find(from_cstr<C>("__AMB__"));
	assert(n.has_value());
	return nt(*n);
}
template <typename C, typename T>
lit<C, T> grammar<C, T>::runtime_nt(const std::basic_string<C>& s) {
	if (!runtime_nts_) runtime_nts_ =
		std::make_unique<nonterminals<C, T>>(runtime_nt_base);
	return lit<C, T>(runtime_nts_->get(s), runtime_nts_.get());
}
template <typename C, typename T>
const std::basic_string<C>& grammar<C, T>::nt_name(size_t n) const {
	return n >= runtime_nt_base ? runtime_nts_->get(n) : nts.get(n);
}
template <typename C, typename T>
const lit<C, T>& grammar<C, T>::get_start() const { return start; }

template <typename C, typename T>
std::vector<std::pair<lit<C, T>, size_t>>
grammar<C, T>::nullable_recursive_productions() const
{
	std::vector<std::pair<lit<C, T>, size_t>> r;
	for (size_t p = 0; p != G.size(); ++p) {
		const lit<C, T>& head = G[p].first;
		if (!head.nt()) continue;
		for (const auto& a : G[p].second) {
			for (size_t i = 0; i != a.size(); ++i) {
				const lit<C, T>& x = a[i];
				if (!x.nt() || x.n() != head.n()) continue;
				bool zero_progress = true;
				for (size_t j = 0; j != a.size(); ++j) {
					if (j == i) continue;
					// a lookahead also consumes nothing
					if (!nullable(a[j]) && !(a[j].nt()
						&& lookahead_prods_.contains(a[j].n())))
					{
						zero_progress = false;
						break;
					}
				}
				if (zero_progress) r.emplace_back(head, p);
			}
		}
	}
	return r;
}

template <typename C, typename T>
std::ostream& grammar<C, T>::check_nullable_recursive_production(
	std::ostream& os) const
{
	auto prods = nullable_recursive_productions();
	if (prods.empty()) {
		os << "No nullable recursive productions found\n";
		return os;
	}
	for (const auto& [head, p] : prods) {
		os << "Warning: nullable recursive production: "
			<< head << " can recurse without consuming input"
			<< " in production: ";
		print_production(os, p);
		os << "\n";
	}
	return os;
}

/// Guard name of production @p p, or nullptr when it is not guarded.
template <typename C, typename T>
const std::string* grammar<C, T>::production_guard(size_t p) const {
	auto it = grdm.find(p);
	return it == grdm.end() ? nullptr : &guards[it->second];
}

#include "parser_term_color_macros.h" // load color macros
#ifdef _MSC_VER
// the color macros need the parameter TC, which hides the global idni::TC
#	pragma warning(push)
#	pragma warning(disable : 4459)
#endif
template <typename C, typename T>
std::ostream& grammar<C, T>::print_production(std::ostream& os,
	const size_t p, bool print_ids, const term::colors& TC,
	bool source) const
{
	const int ID_SIZE   = 6;
	const size_t HEAD_SIZE = 20;
	auto nt_begin = [this, &TC](const lit<C, T>& l) {
		if (!l.nt()) return std::string{};
		return is_cc_fn(l.n()) ? TC_CC : TC_NT;
	};
	std::stringstream ss;
	if (print_ids) ss << "G" << p << ":";
	std::string id = ss.str();
	os << id;
	for (size_t i = id.size(); i < ID_SIZE; ++i) os << " ";
	std::string head = G[p].first.to_std_string();
	ss = {}, ss << "(" << G[p].first.n()<< ")";
	std::string head_id = ss.str();
	os << nt_begin(G[p].first) << head << TC_DEFAULT
		<< TC_NT_ID << head_id << TC_DEFAULT;
	size_t len = head.size() + head_id.size() < HEAD_SIZE
			? HEAD_SIZE - head.size() - head_id.size() : 0;
	for (size_t i = 0; i < len; ++i) os <<" ";
	os << " =>";
	for (size_t j = 0; j != G[p].second.size(); ++j) {
		const auto& c = source ? source_conjunct(p, j) : G[p].second[j];
		if (j != 0) os << " &";
		std::string tc_neg{};
		if (c.neg) tc_neg = TC_NEG, os << " " << tc_neg << "~(";
		const char* look = lookaround_op(c.la);
		for (const auto& l : c) {
			os << " ";
			if (*look) os << TC_NEG << look << TC_DEFAULT, look = "";
			if (l.nt() && is_lookahead_fn(l.n()))
				os << TC_NEG << lookaround_form(l.n()) << TC_DEFAULT
				<< TC_NT_ID << "(" << l.n() << ")" << TC_DEFAULT;
			else if (l.nt() && is_icase_literal(l.n()))
				os << TC_T << icase_form(l.n()) << TC.CLEAR()
					<< tc_neg;
			else if (l.nt())
				os << nt_begin(l) << l.to_std_string() << TC_DEFAULT
				<< TC_NT_ID << "(" <<l.n()<< ")" << TC_DEFAULT;
			else if (l.is_null())
				os << TC_NULL << "null" << TC_DEFAULT;
			else os << TC_T << l.to_std_string() << TC.CLEAR()
				<< tc_neg;
		}
		if (c.neg) os << tc_neg << " )" << TC.CLEAR();
	}
	os << ".";
	if (conjunctive(p)) os << "\t "<< TC_NULL<<"# conjunctive" <<TC_DEFAULT;
	if (!source && has_negation_prefix(p))
		os << "\t " << TC_NULL << "# prefix test" << TC_DEFAULT;
	if (!source && has_suffix_test(p))
		os << "\t " << TC_NULL << "# suffix test" << TC_DEFAULT;
	if (grdm.find(p) != grdm.end()) os << "\t "<< TC_NULL << "# guarded: "
					<< guards[grdm.at(p)] << TC_DEFAULT;
	return os;
}
template <typename C, typename T>
std::ostream& grammar<C, T>::print_internal_grammar(std::ostream& os,
	std::string prep, bool print_ids, const term::colors& TC) const
{
	// a literal with /i prints in its source form, so its rule hides
	for (size_t i = 0; i != G.size(); ++i)
		if (!is_icase_literal(G[i].first.n()))
			print_production(os << prep, i, print_ids, TC) << "\n";
	return os;
}

template <typename C, typename T>
std::ostream& grammar<C, T>::print_internal_grammar_for(std::ostream& os,
	const std::string& nt, std::string prep, bool print_ids,
	const term::colors& TC) const
{
	for (size_t i : reachable_productions(nts(from_str<C>(nt))))
		if (!is_icase_literal(G[i].first.n()))
			print_production(os << prep, i, print_ids, TC) << "\n";
	return os;
}
#ifdef _MSC_VER
#	pragma warning(pop)
#endif
#include "parser_term_color_macros.h" // undef color macros

template <typename C, typename T>
std::set<size_t> grammar<C, T>::reachable_productions(const lit<C, T>& l) const{
	std::set<size_t> ids;
	std::queue<lit<C, T>> q;
	q.push(l);
	while (!q.empty()) {
		lit<C, T> x = q.front();
		q.pop();
		if (x.nt()) {
			const auto& prods = prod_ids_of_literal(x);
			for (const auto& p : prods) {
				if (ids.find(p) != ids.end()) continue;
				ids.insert(p);
				for (const auto& a : G[p].second)
					for (const auto& y : a) if (y.nt()) q.push(y);
			}
		}
	}
	return ids;
}

template <typename C, typename T>
std::set<size_t> grammar<C, T>::nonterminals_over(std::set<size_t> nts) const {
	auto reads_one = [&](size_t prod) {
		for (const auto& a : G[prod].second)
			for (const auto& y : a)
				if (y.nt() && nts.contains(y.n())) return true;
		return false;
	};
	for (bool more = !nts.empty(); more; ) {
		more = false;
		for (const auto& [l, prods] : ntsm)
			if (l.nt() && !nts.contains(l.n())
				&& std::ranges::any_of(prods, reads_one))
					more = nts.insert(l.n()).second;
	}
	return nts;
}

template <typename C, typename T>
std::set<size_t> grammar<C, T>::unreachable_productions(const lit<C, T>& l)
	const
{
	std::set<size_t> ids = reachable_productions(l);
	std::set<size_t> every;
	// A DFA leaf marks a scan in the chart, it is no rule of the source.
	for (size_t i = 0; i != G.size(); ++i)
		if (!regular_leaf_prod_ids_.contains(i)) every.insert(i);
	std::set<size_t> diff;
	std::set_difference(every.begin(), every.end(), ids.begin(), ids.end(),
		std::inserter(diff, diff.begin()));
	return diff;
}

#ifdef DEBUG
template <typename C, typename T>
std::ostream& grammar<C, T>::print_data(std::ostream& os, std::string prep)
	const
{
	os << "nonterminals:\n";
	for (size_t i = 0; i != nts.size(); ++i) {
		os << prep << i << ": " << to_std_string(nts[i]) <<
		(cc_fns.is_lookahead_fn(i) ? " (lookaround)"
			: cc_fns.is_fn(i) ? (cc_fns.is_eof_fn(i) ?
				" (eof)" : " (char class)") : "");
		if (auto it = cc_fns.ranges.find(i); it != cc_fns.ranges.end())
			os << " " << detail::range_text(it->second);
		os << "\n";
	}
	print_internal_grammar(os << "productions:\n", prep);
	os << "nonterminals to productions map:\n";
	for (auto& x : ntsm) {
		os <<prep<< x.first.n() <<": "<< x.first.to_std_string() <<" -";
		for (auto& y : x.second) os << " " << y;
		os << "\n";
	}
	return os;
}
#endif // DEBUG

#ifdef DEBUG
template<typename C, typename T>
std::ostream& print_grammar(std::ostream& os, const grammar<C, T>& g) {
	for (size_t i = 0; i != g.size(); ++i) {
		const auto& x = g[i];
		for (const auto& y : x.second) {
			os << '\t' << to_std_string(x.first) << " =>";
			for (const auto& z : y.first)
				os << " \"" << to_std_string(z) << "\"";
			for (const auto& z : y.second)
				os << ", " << to_std_string(z);
			os << ".\n";
		}
	}
	return os;
}
template <typename C>
std::ostream& print_dictmap(std::ostream& os,
	const std::map<std::basic_string<C>, size_t>& dm)
{
	for (const auto& x : dm)
		os << '\t' << to_std_string(x.first) << ' ' << x.second << "\n";
	return os;
}
#endif // DEBUG

template <typename C, typename T>
std::set<std::pair<lit<C,T>, std::array<size_t,2>>>
grammar<C,T>::derive_all(
	const std::vector<std::pair<lit<C,T>, size_t>>& seeds) const
{
	// Worklist-based bottom-up fixpoint.
	// A "fact" is (literal, {begin, end}) meaning literal covers span [begin,end).
	using span_t = std::array<size_t, 2>;
	using fact   = std::pair<lit<C,T>, span_t>;
	std::set<fact>   derived;
	std::deque<fact> worklist;

	// Seed initial facts: each (lit, pos) gives span [pos, pos+1).
	for (const auto& [l, pos] : seeds) {
		fact f{ l, { pos, pos + 1 } };
		if (derived.insert(f).second)
			worklist.push_back(f);
	}

	while (!worklist.empty()) {
		auto [proven_lit, proven_span] = worklist.front();
		worklist.pop_front();

		// Unit-rule propagation: for every production A -> B (single literal body)
		// where B == proven_lit, derive A with the same span.
		for (size_t p = 0; p < G.size(); ++p) {
			if (is_retired(p)) continue;
			const lit<C,T>& head = G[p].first;
			const std::vector<lits<C,T>>& conjs = G[p].second;
			// A production fires as a unit rule when every conjunction has
			// exactly one literal equal to proven_lit (standard unit rule:
			// one conjunction, one literal).
			if (conjs.size() == 1 && conjs[0].size() == 1
				&& conjs[0][0] == proven_lit)
			{
				fact new_fact{ head, proven_span };
				if (derived.insert(new_fact).second)
					worklist.push_back(new_fact);
			}
		}

		// TODO: binary-rule closure (A -> B C where B covers [i,j] and
		// C covers [j,k] -> A covers [i,k]). Requires span-join over
		// the derived set. Omitted here for simplicity; unit-rule
		// propagation is sufficient for role-hierarchy and simple EL queries.
	}
	return derived;
}

} // idni namespace
