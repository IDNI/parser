// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN

#include "init_test.h"
#include "failing_new.h"

#include <array>
#include <atomic>
#include <chrono>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "utility/tree_options.h"
#include "parser.h"

struct is_capture_predicate {

	bool operator()(const tref& n) const {
		auto v = chtree::get(n).value;
		return v == 'X' || v == 'Y' || v == 'Z';
	}
};

TEST_SUITE("structural equality") {

	TEST_CASE_FIXTURE(test_tree_fixture, "map") {
		std::map<tref, tref> m;
		m[in] = n('h'); // e
		m[chtree::get(in).first()] = n('j'); // e b
		m[chtree::get(in).second()] = n('c'); // e e
		m[chtree::get(in)[0][0][1].get()] = n('e'); // e b d h
		auto it = m.find(in);
		CHECK(it != m.end());
		CHECK(it->second == n('h'));
		it = m.find(chtree::get(in).first());
		CHECK(it != m.end());
		CHECK(it->second == n('j'));
		it = m.find(chtree::get(in).second());
		CHECK(it != m.end());
		CHECK(it->second == n('c'));
		it = m.find(n('h'));
		CHECK(it != m.end());
		CHECK(it->second == n('e'));
	}

	TEST_CASE_FIXTURE(test_tree_fixture, "set") {
		std::set<tref> s;
		s.insert(in);
		s.insert(chtree::get(in).first());
		s.insert(chtree::get(in).second());
		s.insert(chtree::get(in)[0][0][1].get());
		s.insert(chtree::get(in)[1][1][1].get()); // e e b e
		s.insert(n('h'));
		s.insert(n('e'));
		CHECK(s.size() == 6);
		CHECK(s.contains(n('h')));
		CHECK(s.contains(n('e')));
		CHECK(s.contains(in));
		CHECK(s.contains(chtree::get(in).first()));
		CHECK(s.contains(chtree::get(in).second()));
		CHECK(s.contains(chtree::get(in)[0][0][1].get()));
		CHECK(s.contains(chtree::get(in)[1][1][1].get()));
	}

	TEST_CASE_FIXTURE(test_tree_fixture, "unordered_map") {
	}

	TEST_CASE_FIXTURE(test_tree_fixture, "unordered_set") {
	}

}

TEST_SUITE("subtree equality") {

	TEST_CASE_FIXTURE(test_tree_fixture, "subtree_map") {
		subtree_map<char, tref> m;
		const auto& root = chtree::get(in);
		m[in] = n('h'); // e
		m[root.first()] = n('j'); // e b
		m[root.second()] = n('c'); // e e
		m[root[0][0][1].get()] = n('e'); // e b d h
		m[root[0][2][0].get()] = n('p'); // e b c g
		auto it = m.find(in);
		CHECK(it != m.end());
		CHECK(it->second == n('h'));
		it = m.find(root.first());
		CHECK(it != m.end());
		CHECK(it->second == n('j'));
		it = m.find(root.second());
		CHECK(it != m.end());
		CHECK(it->second == n('c'));
		it = m.find(n('h'));
		CHECK(it != m.end());
		CHECK(it->second == n('e'));
		it = m.find(root[0][2][0].get());
		CHECK(it != m.end());
		CHECK(it->second == n('p'));
		CHECK(m.size() == 5);
		m[root[1][1][1].get()] = n('e'); // e e b g
		CHECK(m.size() == 5);
		it = m.find(root[1][1][1].get());
		CHECK(it != m.end());
		CHECK(it->second == n('e'));
		it = m.find(root[0][2][0].get());
		CHECK(it != m.end());
		CHECK(it->second == n('e'));
	}

	TEST_CASE_FIXTURE(test_tree_fixture, "subtree_set") {
		subtree_set<char> s;
		s.insert(in);
		s.insert(chtree::get(in).first());
		s.insert(chtree::get(in).second());
		s.insert(chtree::get(in)[0][0][1].get());
		s.insert(chtree::get(in)[0][2][0].get());
		s.insert(chtree::get(in)[1][1][1].get());
		CHECK(s.size() == 5);
		CHECK(s.contains(in));
		CHECK(s.contains(chtree::get(in).first()));
		CHECK(s.contains(chtree::get(in).second()));
		CHECK(s.contains(chtree::get(in)[0][0][1].get()));
		CHECK(s.contains(chtree::get(in)[0][2][0].get()));
		CHECK(s.contains(chtree::get(in)[1][1][1].get()));
		CHECK(!s.contains(n('f')));
		CHECK(!s.contains(n('g')));
	}

}

TEST_SUITE("basic test") {

	TEST_CASE("char as node") {
		using nd_t = char;
		using tree = lcrs_tree<nd_t>;
		nd_t n1, n2, n3, n4;
		n1 = '1';
		n2 = '2', n3 ='3', n4= '4';
		{
			nd_t child [] = {n2, n3};
			auto tid = tree::get(n1, child, 2);
			const auto& t = tree::get(tid);
			// t.print(std::cout);
			CHECK( t.value == n1 );
			CHECK( t.children_size() == 2 );
			CHECK( t.first_tree().value == n2 );
			CHECK( t.child_tree(0).value == n2 );
			CHECK( t.child_tree(1).value == n3 );
			CHECK( t.l == t.left_child() );
			CHECK( t.l == t.first() );
			CHECK( t.l == t.child(0) );
			CHECK( tree::get(t.l).r == t.child(1) );
			CHECK( tree::get(tree::get(t.l).r).r == t.child(2) );
			CHECK( t.child_tree(0) == t[0] );
			CHECK( t.child_tree(1) == t[1] );
			CHECK( t.first_tree() == tree::get(t.l) );
			CHECK( t.first_tree() == t.child_tree(0) );
			CHECK( t.first_tree() == tree::get(t.child(0)) );
			CHECK( t.second_tree() == t.child_tree(1) );
			CHECK( t.second_tree() == tree::get(t.child(1)) );
			CHECK( t.second_tree() == tree::get(t.second()) );
		}
		// above handle goes out of scope
		{
			nd_t arr [] = { n1, n2, n3, n4 };
			auto id = tree::get(n2, arr, 4);
			//get shared handle for id to avoid being gced.
			auto sh = tree::geth(id);
			//print though id
			const auto& t = tree::get(id);
			// t.print(std::cout);
			CHECK( t.value == n2 );
			CHECK( t.children_size() == 4 );
			CHECK( t.child_tree(0).value == n1 );
			CHECK( t.child_tree(1).value == n2 );
			CHECK( t.child_tree(2).value == n3 );
			CHECK( t.child_tree(3).value == n4 );
			CHECK( t.l == t.left_child() );
			CHECK( t.l == t.first() );
			CHECK( t.l == t.child(0) );
			CHECK( t.first_tree() == tree::get(t.l) );
			CHECK( t.first_tree() == t.child_tree(0) );
			CHECK( t.first_tree() == tree::get(t.child(0)) );
			CHECK( t.second_tree() == tree::get(t.child(1)) );
			CHECK( t.second_tree() == t.child_tree(1) );
			CHECK( t.second_tree() == tree::get(t.second()) );
			CHECK( t.third_tree() == tree::get(t.child(2)) );
			CHECK( t.third_tree() == t.child_tree(2) );
			CHECK( t.third_tree() == tree::get(t.third()) );
			CHECK( tree::get(t.child(3)) == t.child_tree(3) );
			CHECK( t[3] == tree::get(t.child(3)) );
			// prev tree handle that was out of scope is garbage out
			bintree<nd_t>::gc();

			// print through sh handle (different id) but same tree
			const auto& t2 = tree::get(sh);
			// t2.print(std::cout);
			CHECK( t2.get() == id );
			CHECK( t2.value == n2 );
			CHECK( t2.children_size() == 4 );
			CHECK( t2.child_tree(0).value == n1 );
			CHECK( t2.child_tree(1).value == n2 );
			CHECK( t2.child_tree(2).value == n3 );
			CHECK( t2.child_tree(3).value == n4 );
			// create a new tree
			auto h3 = bintree<nd_t>::get('C', sh->get(), sh->get());
			const auto& t3 = tree::get(h3);
			// t3.print(std::cout);
			CHECK( t3.value == 'C' );
			CHECK( t3.has_right_sibling() );
			CHECK( t3.has_child() );
			CHECK( t3.children_size() == 1 );
			CHECK( t3.first_tree().value == n2 );
			CHECK( t3.right_sibling_tree().value == n2 );
			CHECK( t3.only_child() == t3.first() );
			CHECK( t3.only_child() == t3.left_child() );
			CHECK( t3.only_child() == t3.child(0) );
			CHECK( t3.only_child() == t3.l );
			CHECK( tree::get(t3.only_child()) == t3.only_child_tree() );
			CHECK( tree::get(t3.only_child()) == tree::get(t3.l) );
		}
		bintree<nd_t>::gc();
	}

	TEST_CASE("string as node") {
		using nd_t = std::string;
		using tree = lcrs_tree<nd_t>;
		nd_t n1,n2, n3, n4;
		n1 = "1";
		n2 = "2", n3 ="3", n4= "4";
		{
			nd_t child [] = {n2, n3};
			auto tid = tree::get(n1, child,
						sizeof(child) / sizeof(nd_t));
			auto t = tree::get(tid);
			// t.print(std::cout);
			CHECK( t.value == n1 );
			CHECK( t.children_size() == 2 );
			CHECK( t.child_tree(0).value == n2 );
			CHECK( t.child_tree(1).value == n3 );
			CHECK( t.l == t.left_child() );
			CHECK( t.l == t.first() );
			CHECK( t.l == t.child(0) );
			CHECK( tree::get(t.l) == t.first_tree() );
			CHECK( tree::get(t.l) == t.child_tree(0) );
			CHECK( tree::get(t.l) == tree::get(t.child(0)) );
			CHECK( t.second_tree() == tree::get(t.child(1)) );
			CHECK( t.second_tree() == t.child_tree(1) );
			CHECK( t.second_tree() == tree::get(t.second()) );
		}
		// above handle goes out of scope
		{
			nd_t arr [] = { n1, n2, n3, n4 };
			auto id = tree::get(n2, arr, sizeof(arr) / sizeof(nd_t));
			//get shared handle for id to avoid being gced.
			auto sh = bintree<nd_t>::geth(id);
			//print though id
			const auto& t = tree::get(id);
			// t.print(std::cout);
			CHECK( t.value == n2 );
			CHECK( t.children_size() == 4 );
			CHECK( t.child_tree(0).value == n1 );
			CHECK( t.child_tree(1).value == n2 );
			CHECK( t.child_tree(2).value == n3 );
			CHECK( t.child_tree(3).value == n4 );
			CHECK( t.l == t.left_child() );
			CHECK( t.l == t.first() );
			CHECK( t.l == t.child(0) );
			CHECK( tree::get(t.l) == t.first_tree() );
			CHECK( tree::get(t.l) == t.child_tree(0) );
			CHECK( tree::get(t.l) == tree::get(t.child(0)) );
			CHECK( t.second_tree() == tree::get(t.child(1)) );
			CHECK( t.second_tree() == t.child_tree(1) );
			CHECK( t.second_tree() == tree::get(t.second()) );
			CHECK( t.third_tree() == tree::get(t.child(2)) );
			CHECK( t.third_tree() == t.child_tree(2) );
			CHECK( t.third_tree() == tree::get(t.third()) );
			CHECK( tree::get(t.child(3)) == t.child_tree(3) );
			CHECK( t[3] == tree::get(t.child(3)) );
			// prev tree handle that was out of scope is garbage out
			bintree<nd_t>::gc();

			// print through sh handle (different id) but same tree
			const auto& t2 = tree::get(sh);
			// t2.print(std::cout);
			CHECK( t2.value == n2 );
			CHECK( t2.children_size() == 4 );
			CHECK( t2.child_tree(0).value == n1 );
			CHECK( t2.child_tree(1).value == n2 );
			CHECK( t2.child_tree(2).value == n3 );
			CHECK( t2.child_tree(3).value == n4 );

			// create a new tree through bintree
			auto h3 = bintree<nd_t>::get("C", sh->get(), sh->get());
			const auto& t3 = tree::get(h3);
			// t3.print(std::cout);
			CHECK( t3.value == "C" );
			CHECK( t3.has_right_sibling() );
			CHECK( t3.has_child() );
			CHECK( t3.children_size() == 1 );
			CHECK( t3.first_tree().value == n2 );
			CHECK( t3.right_sibling_tree().value == n2 );
			// dont save its handle
		}
		bintree<nd_t>::gc();
	}
}

TEST_SUITE("node") {

	TEST_CASE("node constructor: given a value, the node has that value") {
		auto d1 = d('a');
		CHECK( d1.value == 'a' );
		CHECK( d1.children_size() == 0 );
	}

	TEST_CASE("node constructor: given a value and children, the node has that value "
			"and children") {
		auto d1 = d('a', {n('b'), n('c'), n('d')});
		CHECK( d1.value == 'a' );
		CHECK( d1.children_size() == 3 );
		CHECK( d1.child_tree(0).value == 'b' );
		CHECK( d1.child_tree(1).value == 'c' );
		CHECK( d1.child_tree(2).value == 'd' );
	}
	TEST_CASE("node order: given two simple nodes, the order is given by the order "
			"of the syms") {
		CHECK( d('a') < d('b') );
	}

	TEST_CASE("node order: given two nodes with same value and different children, "
			"one is bigger than the other") {
		auto d1 = d('a', {n('b')});
		auto d2 = d('a', {n('b'), n('c')});
		CHECK( ((d1 < d2) || (d2 < d1)) );
	}

	TEST_CASE("node order: given two nodes with the same value and children, neither "
			"of them is bigger than the other") {
		auto d1 = d('a', {n('b'), n('c'), n('d')});
		auto d2 = d('a', {n('b'), n('c'), n('d')});
		CHECK( (!(d1 < d2) && !(d2 < d1)) );
	}

	TEST_CASE("node equality: given two simple nodes with the same value, they "
			"are equal") {
		CHECK( d('a') == d('a') );
	}

	TEST_CASE("node equality: given two nodes with the same value and children, "
			"they are equal") {
		CHECK( d('a', {n('b'), n('c'), n('d')})
				== d('a', {n('b'), n('c'), n('d')}) );
	}

	TEST_CASE("node equality: given two simple nodes with different syms, they "
			"are not equal") {
		CHECK( d('a') != d('b') );
	}

	TEST_CASE("node equality: given two nodes with different syms and same children, "
			"they are not equal") {
		CHECK( d('a', {n('b'), n('c'), n('d')}) != d('b', {n('b'), n('c'), n('d')}) );
	}

	TEST_CASE("node equality: given two nodes with same syms and different children, "
			"they are equal") {
		CHECK( d('a', {n('b'), n('c'), n('d')})
				== d('a', {n('b'), n('c'), n('d')}) );
	}
}

TEST_SUITE("make_node") {

	TEST_CASE("make_node uniqueness: given two simple nodes with the same value, it "
			"returns the same node") {
		auto n1 = n('a');
		auto n2 = n('a');
		CHECK( n1 == n2 );
	}

	TEST_CASE("make_node uniqueness: given two nodes with the same value and children, "
			"it returns the same node") {
		auto n1 = n('a', {n('b'), n('c'), n('d')});
		auto n2 = n('a', {n('b'), n('c'), n('d')});
		CHECK( n1 == n2 );
	}

	TEST_CASE("make_node uniqueness: given two nodes with different value and same "
			"children, it returns the different nodes") {
		auto n1 = n('a', {n('b'), n('c'), n('d')});
		auto n2 = n('b', {n('b'), n('c'), n('d')});
		CHECK( n1 != n2 );
	}

	TEST_CASE("make_node uniqueness: given two nodes with same value and different "
			"children, it returns the different nodes") {
		auto n1 = n('a', {n('b'), n('c'), n('d')});
		auto n2 = n('a', {n('b'), n('c'), n('e')});
		CHECK( n1 != n2 );
	}
}

TEST_SUITE("tree_builder") {

	using builder = tree_builder<chtree>;

	TEST_CASE("tree_builder: a builder with one node converts to that node") {
		tref a = n('a', {n('b')});
		builder b(a);
		CHECK( b.size() == 1 );
		CHECK( tref(b) == a );
	}

	TEST_CASE("tree_builder: an empty builder wraps into a leaf node") {
		builder b;
		CHECK( b.empty() );
		tref leaf = b | 'a';
		CHECK( leaf == n('a') );
	}

	TEST_CASE("tree_builder: a wrap gives one node with the children in order") {
		tref t = builder({ n('b'), n('c') }) | 'a';
		CHECK( t == n('a', {n('b'), n('c')}) );
		tref nested = builder({ n('b'), n('c') }) | 'x' | 'y';
		CHECK( nested == n('y', {n('x', {n('b'), n('c')})}) );
	}

	TEST_CASE("tree_builder: the comma accumulates the children in order") {
		builder acc = (builder(n('b')), builder({ n('c'), n('d') }),
			builder(n('e')) | 'f');
		CHECK( acc.size() == 4 );
		tref t = acc | 'a';
		CHECK( t == n('a', {n('b'), n('c'), n('d'), n('f', {n('e')})}) );
		CHECK( tref((builder(), builder(n('b')))) == n('b') );
	}

#ifdef NDEBUG
	TEST_CASE("tree_builder: a builder without exactly one node converts to "
			"nullptr") {
		CHECK( tref(builder()) == nullptr );
		CHECK( tref(builder({ n('b'), n('c') })) == nullptr );
	}
#endif

	TEST_CASE("tree_builder: a shared child keeps its value in each parent") {
		tref s = n('s', {n('t')});
		tref twice = (builder(s), builder(s)) | 'a';
		CHECK( twice == n('a', {s, s}) );
		CHECK( cmp(chtree::get(twice).first(), s) );
		CHECK( cmp(chtree::get(twice).second(), s) );
		tref l = builder(s) | 'l';
		tref r = builder(s) | 'r';
		tref both = builder({ l, r }) | 'p';
		CHECK( both == n('p', {n('l', {s}), n('r', {s})}) );
		CHECK( s == n('s', {n('t')}) );
	}

	TEST_CASE("tree_builder: a parser tree takes pnode values") {
		using P = parser<char>;
		nonterminals<char> nts;
		auto nt = [&](const char* name) -> P::pnode {
			return { lit<char>(nts.get(std::string(name)), &nts), { 0, 0 } };
		};
		auto t = [](char c) -> P::pnode { return { lit<char>(c), { 0, 0 } }; };
		using pbuilder = tree_builder<P::tree>;
		tref one = P::tree::get(t('1'));
		tref two = P::tree::get(t('2'));
		tref got = (pbuilder(one) | nt("int"), pbuilder(P::tree::get(t('+'))),
			pbuilder(two) | nt("int")) | nt("add") | nt("expr");
		tref expected = P::tree::get(nt("expr"), P::tree::get(nt("add"), trefs{
			P::tree::get(nt("int"), one), P::tree::get(t('+')),
			P::tree::get(nt("int"), two) }));
		CHECK( got == expected );
		CHECK( P::tree::get(got).get_terminals() == "1+2" );
	}
}


TEST_SUITE("post_order_traverser") {

	struct collect_predicate {
		bool operator()(tref n) { return nodes.push_back(n), true; }
		trefs nodes;
	};

	template<typename wrapped_t>
	struct collect_visitor {
		collect_visitor(wrapped_t& wrapped) : wrapped(wrapped) { }
		tref operator()(tref n) {
			return nodes.push_back(wrapped(n)), nodes.back();
		}
		trefs nodes;
		wrapped_t& wrapped;
	};

	TEST_CASE("post_order_traverser: given a simple tree, it visits the root node") {
		tref root = n('a');
		collect_visitor<decltype(idni::identity)> visited{idni::identity};
		trefs expected {root};
		post_order_traverser<char, decltype(visited),
			decltype(all)>(visited, all)(root);
		CHECK( cmp(visited.nodes, expected) );
	}

	TEST_CASE("post_order_traverser: given a tree with two children, it visits "
			"the children and then the root") {
		tref root = n('a', {n('b'), n('c')});
		collect_visitor<decltype(idni::identity)> visited{idni::identity};
		trefs expected {n('b'), n('c'), root};
		post_order_traverser<char, decltype(visited),
			decltype(all)>(visited, all)(root);
		CHECK( cmp(visited.nodes, expected) );
	}

	TEST_CASE("post_order_traversal: given tree with underlying diamond like DAG, "
			"it visits the children and then the root") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		collect_visitor<decltype(idni::identity)> visited{idni::identity};
		trefs expected {n('d'), n('b', {n('d')}), n('c', {n('d')}), root};
		post_order_traverser<char, decltype(visited),
			decltype(all)>(visited, all)(root);
		CHECK( cmp(visited.nodes, expected) );
	}
}

TEST_SUITE("map_transformer") {

	TEST_CASE("map_transformer: given a simple tree and a visitor, it returns a "
			"new tree with the changes applied by the visitor") {
		tref root = n('a');
		auto transform = [](char c) { return c == 'a' ? 'z' : c; };
		map_transformer<char, decltype(transform)> map{transform};
		tref expected { n('z') };
		tref result = post_order_traverser<char, decltype(map),
			decltype(all)>(map, all)(root);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("map_transformer: given a tree with two children and a visitor, "
			"it returns a new tree with the changes applied by the visitor") {
		tref root = n('a', {n('b'), n('c')});
		auto transform = [](char c) { return c == 'b' ? 'z' : c; };
		map_transformer<char, decltype(transform)> map{transform};
		tref expected { n('a', {n('z'), n('c')}) };
		tref result = post_order_traverser<char, decltype(map),
			decltype(all)>(map, all)(root);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("map_transformer: given a tree with underlying diamond like DAG "
			"and a visitor, it returns a new tree with the changes applied by "
			"the visitor") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		auto transform = [](char c) { return c == 'd' ? 'z' : c; };
		map_transformer<char, decltype(transform)> map{transform};
		tref expected { n('a', {n('b', {n('z')}), n('c', {n('z')})}) };
		tref result = post_order_traverser<char, decltype(map),
			decltype(all)>(map, all)(root);
		CHECK( cmp(result, expected) );
	}
}

TEST_SUITE("replace_transformer") {

	TEST_CASE("replace_transformer: given a simple tree and a visitor, it returns "
			"a new tree with the provided replacements") {
		tref root = n('a');
		subtree_map<char, tref> m;
		m[root] = n('z');
		replace_transformer<char> replace{m};
		tref expected { n('z') };
		auto result = post_order_traverser<char, decltype(replace),
			decltype(all)>(replace, all)(root);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("replace_transform: given a tree with two children and a visitor, "
			"it returns a new tree with the provided replacements") {
		tref root = n('a', {n('b'), n('c')});
		subtree_map<char, tref> m;
		m[n('b')] = n('z');
		replace_transformer<char> replace{m};
		tref expected { n('a', {n('z'), n('c')}) };
		tref result = post_order_traverser<char,
			decltype(replace), decltype(all)>(replace, all)(root);
		// chtree::get(root).print(std::cout << "input: ");
		// chtree::get(expected).print(std::cout << "expected: ");
		// chtree::get(result).print(std::cout << "result: ");
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("replace_transform: given a tree with underlying diamond like DAG "
			"and a visitor, it returns a new tree with the provided replacements") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		subtree_map<char, tref> m;
		m[n('d')] = n('z');
		replace_transformer<char> replace{m};
		tref expected { n('a', {n('b', {n('z')}), n('c', {n('z')})}) };
		tref result = post_order_traverser<char, decltype(replace), decltype(all)>(replace, all)(root);
		CHECK( cmp(result, expected) );
	}
	// TODO (LOW) write tests corresponding to related functions
}

TEST_SUITE("select_top_predicate") {

	TEST_CASE("select_top_predicate: given a simple tree whose root satisfies the "
			"predicate, it returns the root") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'a'; };
		trefs selected;
		trefs expected{ root };
		select_top_predicate<decltype(predicate)>
					select{ predicate, selected };
		post_order_traverser<char, decltype(idni::identity),
			decltype(select)>(idni::identity, select)(root);
		CHECK( cmp(selected, expected) );
	}

	TEST_CASE("select_top_predicate: given a simple tree whose root does not "
			"satisfy the predicate, it returns an empty vector") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'; };
		trefs selected;
		trefs expected {};
		select_top_predicate<decltype(predicate)>
					select{ predicate, selected };
		post_order_traverser<char, decltype(idni::identity),
			decltype(select)>(idni::identity, select)(root);
		CHECK( cmp(selected, expected) );
	}


	TEST_CASE("selected_top_predicate: given a tree with two children that satisfy "
			"the predicate, it returns the children satisfying the predicate") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) {
			char v = chtree::get(n).value;
			return v == 'b' || v == 'c';
		};
		trefs selected;
		trefs expected {n('b'), n('c')};
		select_top_predicate<decltype(predicate)>
					select{ predicate, selected };
		post_order_traverser<char, decltype(idni::identity),
			decltype(select)>(idni::identity, select)(root);
		CHECK( cmp(selected, expected) );
	}

	TEST_CASE("select_top_predicate: given a tree with two children that do not "
			"satisfy the predicate, it returns an empty vector satisfying the "
			"predicate") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) {
			char v = chtree::get(n).value;
			return v == 'd' || v == 'e';
		};
		trefs selected;
		trefs expected {};
		select_top_predicate<decltype(predicate)>
					select{ predicate, selected };
		post_order_traverser<char, decltype(idni::identity),
			decltype(select)>(idni::identity, select)(root);
		CHECK( cmp(selected, expected) );
	}

	TEST_CASE("select_top_predicate: given a tree with underlying diamond like "
			"DAG and a visitor, it returns a vector with only one bottom node "
			"satisfying the predicate") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		auto predicate = [](tref n) {
			return chtree::get(n).value == 'd';
		};
		trefs selected;
		trefs expected {n('d')};
		select_top_predicate<decltype(predicate)>
					select{ predicate, selected };
		post_order_traverser<char, decltype(idni::identity),
			decltype(select)>(idni::identity, select)(root);
		CHECK( cmp(selected, expected) );
	}

	TEST_CASE("select_top_predicate: given a tree with underlying diamond like "
			"DAG and a visitor, it returns a vector the two top nodes satisfying "
			"the predicate") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		auto predicate = [](tref n) {
			char v = chtree::get(n).value;
			return v == 'b' || v == 'c';
		};
		trefs selected;
		trefs expected {n('b', {n('d')}), n('c', {n('d')})};
		select_top_predicate<decltype(predicate)>
					select{ predicate, selected };
		post_order_traverser<char, decltype(idni::identity),
			decltype(select)>(idni::identity, select)(root);
		CHECK( cmp(selected, expected) );
	}

	// TODO (LOW) write tests corresponding to related functions
}

// TODO (MEDIUM) write tests for select_subnodes predicates
// TODO (MEDIUM) write tests for select_subnodes functions


TEST_SUITE("select_all_predicate") {

	TEST_CASE("select_all_predicate: given a simple tree whose root satisfies "
			"the predicate, it returns the root") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'a'; };
		trefs selected;
		trefs expected {root};
		select_all_predicate<decltype(predicate)> select{predicate, selected};
		post_order_traverser<char, decltype(idni::identity),
			decltype(select)>(idni::identity, select)(root);
		CHECK( cmp(selected, expected) );
	}

	TEST_CASE("select_all_predicate: given a simple tree whose root does not "
			"satisfy the predicate, it returns an empty vector") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'; };
		trefs selected;
		trefs expected {};
		select_all_predicate<decltype(predicate)> select{predicate, selected};
		post_order_traverser<char, decltype(idni::identity),
			decltype(select)>(idni::identity, select)(root);
		CHECK( cmp(selected, expected) );
	}

	TEST_CASE("select_all_predicate: given a tree with two children that satisfy "
			"the predicate, it returns the children satisfying the predicate") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'
					|| chtree::get(n).value == 'c'; };
		trefs selected;
		trefs expected {n('b'), n('c')};
		select_all_predicate<decltype(predicate)> select{predicate, selected};
		post_order_traverser<char, decltype(idni::identity),
			decltype(select)>(idni::identity, select)(root);
		CHECK( cmp(selected, expected) );
	}

	TEST_CASE("select_all_predicate: given a tree with two children that do not "
			"satisfy the predicate, it returns an empty vector satisfying the "
			"predicate") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'd'
					|| chtree::get(n).value == 'e'; };
		trefs selected;
		trefs expected {};
		select_all_predicate<decltype(predicate)> select{predicate, selected};
		post_order_traverser<char, decltype(idni::identity),
			decltype(select)>(idni::identity, select)(root);
		CHECK( cmp(selected, expected) );
	}

	TEST_CASE("select_all_predicate: given a tree with underlying diamond like "
			"DAG and a visitor, it returns a vector with only one bottom node "
			"satisfying the predicate") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		auto predicate = [](tref n) { return chtree::get(n).value == 'd'; };
		trefs selected;
		trefs expected {n('d')};
		select_all_predicate<decltype(predicate)> select{predicate, selected};
		post_order_traverser<char, decltype(idni::identity),
			decltype(select)>(idni::identity, select)(root);
		CHECK( cmp(selected, expected) );
	}

	TEST_CASE("select_all_predicate: given a tree with underlying diamond like "
			"DAG and a visitor, it returns a vector the two top nodes satisfying "
			"the predicate") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'
					|| chtree::get(n).value == 'c'; };
		trefs selected;
		trefs expected {n('b', {n('d')}), n('c', {n('d')})};
		select_all_predicate<decltype(predicate)> select{predicate, selected};
		post_order_traverser<char, decltype(idni::identity),
			decltype(select)>(idni::identity, select)(root);
		CHECK( cmp(selected, expected) );
	}
}

TEST_SUITE("find_top_predicate") {

	TEST_CASE("find_top_predicate: given a simple tree whose root satisfies the "
			"predicate, it returns the root") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'a'; };
		tref found = nullptr;
		tref expected{ root };
		find_top_predicate<decltype(predicate)> find{predicate, found};
		post_order_traverser<char, decltype(idni::identity),
			decltype(find)>(idni::identity, find)(root);
		CHECK( cmp(found, expected) );
	}

	TEST_CASE("find_top_predicate: given a simple tree whose root does not "
			"satisfy the predicate, it returns an empty optional") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'; };
		tref found = nullptr;
		find_top_predicate<decltype(predicate)> find{predicate, found};
		post_order_traverser<char, decltype(idni::identity),
			decltype(find)>(idni::identity, find)(root);
		CHECK( cmp(found, nullptr) );
	}

	TEST_CASE("find_top_predicate: given a tree with two children that satisfy "
			"the predicate, it returns the first child satisfying the predicate") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'
					|| chtree::get(n).value == 'c'; };
 		tref found = nullptr;
		tref expected = n('b');
		find_top_predicate<decltype(predicate)> find{predicate, found};
		post_order_traverser<char, decltype(idni::identity),
			decltype(find)>(idni::identity, find)(root);
		CHECK( cmp(found, expected) );
	}

	TEST_CASE("find_top_predicate: given a tree with two children that do not "
			"satisfy the predicate, it returns an empty optional") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'd'
					|| chtree::get(n).value == 'e'; };
		tref found = nullptr;
		find_top_predicate<decltype(predicate)> find{predicate, found};
		post_order_traverser<char, decltype(idni::identity),
			decltype(find)>(idni::identity, find)(root);
		CHECK( cmp(found, nullptr) );
	}

	TEST_CASE("find_top_predicate: given a tree with underlying diamond like "
			"DAG and a visitor, it returns the top node satisfying the predicate") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		auto predicate = [](tref n) { return chtree::get(n).value == 'c'; };
		tref found = nullptr;
		tref expected = n('c', {n('d')});
		find_top_predicate<decltype(predicate)> find{predicate, found};
		post_order_traverser<char, decltype(idni::identity),
			decltype(find)>(idni::identity, find)(root);
		CHECK( cmp(found, expected) );
	}
}

// TODO (LOW) write tests for replace

TEST_SUITE("logical predicates") {

	TEST_CASE("true_predicate: given a node, it always returns true") {
		auto t = true_predicate;
		CHECK( t(n('a')) );
	}

	TEST_CASE("false_predicate: given a node, it always returns false") {
		auto f = false_predicate;
		CHECK( !f(n('a')) );
	}

	TEST_CASE("and_predicate: given a true and a false predicate, it computes "
			"the true table") {
		auto t = true_predicate;
		auto f = false_predicate;
		CHECK( and_predicate(t, t)(n('a')) );
		CHECK( !and_predicate(t, f)(n('a')) );
		CHECK( !and_predicate(f, t)(n('a')) );
		CHECK( !and_predicate(f, f)(n('a')) );
	}

	TEST_CASE("or_predicate: given a true and a false predicate, it computes "
			"the true table") {
		auto t = true_predicate;
		auto f = false_predicate;
		CHECK( or_predicate(t, t)(n('a')) );
		CHECK( or_predicate(t, f)(n('a')) );
		CHECK( or_predicate(f, t)(n('a')) );
		CHECK( !or_predicate(f, f)(n('a')) );
	}

	TEST_CASE("neg_predicate: given a true and a false predicate, it computes "
			"the true table") {
		auto t = true_predicate;
		auto f = false_predicate;
		CHECK( !neg_predicate(t)(n('a')) );
		CHECK( neg_predicate(f)(n('a')) );
	}
}

TEST_SUITE("trim_top") {

	TEST_CASE("trim_top: given a simple tree and a predicate not satisfied by "
			"the root, it returns the tree itself whatever the predicate") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'c'; };
		tref expected {root};
		tref result = trim_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("trim_top: given a simple tree and a predicate satisfied by the "
			"root, it returns the tree itself whatever the predicate") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'a'; };
		tref expected {root};
		tref result = trim_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("trim_top: given a tree with two children -the right one matching "
			"the predicate-, it returns the tree without the matching child") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'c'; };
		tref expected {n('a', {n('b')})};
		tref result = trim_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("trim_top: given a tree with two children -the left one matching "
			"the predicate-, it returns the tree without the matching child") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'; };
		tref expected {n('a', {n('c')})};
		tref result = trim_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("trim_top: given a tree with two children -both matching the "
			"predicate-, it returns the root") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'
					|| chtree::get(n).value == 'c'; };
		tref expected { n('a') };
		tref result = trim_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("trim_top: given a tree with two children -none matching the "
			"predicate-, it returns the given tree") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'd'
					|| chtree::get(n).value == 'e'; };
		tref expected { root };
		tref result = trim_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("trim_top: given a tree with underlying diamond like DAG and a "
			"predicate not satisfied by the nodes, it returns the tree itself") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		auto predicate = [](tref n) { return chtree::get(n).value == 'e'; };
		tref expected {root};
		tref result = trim_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("trim_top: given a tree with underlying diamond like DAG and a "
			"predicate satisfied by the bottom, it returns the tree without it") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		auto predicate = [](tref n) { return chtree::get(n).value == 'd'; };
		tref expected {n('a', {n('b'), n('c')})};
		tref result = trim_top<char, decltype(predicate)>(root, predicate);
		// if (result == nullptr) std::cout << "result: nullptr\n";
		// else chtree::get(result).print(std::cout << "result:");
		CHECK( cmp(result, expected) );
	}
}


// TEST_SUITE("select_subnodes") { }


TEST_SUITE("select_top") {

	TEST_CASE("select_top: given a simple tree and a predicate not satisfied "
			"by the root, it returns the an empty collection") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'c'; };
		CHECK( select_top<char, decltype(predicate)>(root, predicate).empty() );
	}

	TEST_CASE("select_top: given a simple tree and a predicate satisfied by "
			"the root, it returns the root") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'a'; };
		trefs expected {root};
		trefs result = select_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("select_top: given a tree with two children -the right one "
			"matching the predicate-, it returns the matching child") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'c'; };
		trefs expected {n('c')};
		trefs result = select_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("select_top: given a tree with two children -the left one "
			"matching the predicate-, it returns the matching child") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'; };
		trefs expected {n('b')};
		trefs result = select_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("select_top: given a tree with two children -both matching "
			"the predicate-, it returns the left one") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'
					|| chtree::get(n).value == 'c'; };
		trefs expected { n('b'), n('c') };
		trefs result = select_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("select_top: given a tree with underlying diamond like DAG and "
			"a predicate satisfied by the bottom, it returns the bottom") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		auto predicate = [](tref n) { return chtree::get(n).value == 'd'; };
		trefs expected {n('d')};
		trefs result = select_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}
}

TEST_SUITE("select_all") {

	TEST_CASE("select_all: given a simple tree and a predicate not satisfied "
			"by the root, it returns an empty collection") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'c'; };
		trefs expected {};
		trefs result = select_all<char, decltype(predicate)>(root, predicate);
		CHECK( cmp<char>(result, expected) );
	}

	TEST_CASE("select_all: given a simple tree and a predicate satisfied by "
			"the root, it returns the root") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'a'; };
		trefs expected {root};
		trefs result = select_all<char, decltype(predicate)>(root, predicate);
		CHECK( cmp<char>(result, expected) );
	}

	TEST_CASE("select_all: given a tree with two children -the right one "
			"matching the predicate-, it returns the matching child") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'c'; };
		trefs expected {n('c')};
		trefs result = select_all<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("select_all: given a tree with two children -the left one "
			"matching the predicate-, it returns the matching child") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'; };
		trefs expected {n('b')};
		trefs result = select_all<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("select_all: given a tree with two children -both matching the "
			"predicate-, it returns both") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'
					|| chtree::get(n).value == 'c'; };
		trefs expected { n('b'), n('c') };
		trefs result = select_all<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("select_all: given a tree with two children -both matching the "
			"predicate-, it returns both") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'
					|| chtree::get(n).value == 'c'; };
		trefs expected { n('b'), n('c') };
		trefs result = select_all<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}
}

// select_all_until
// select_top_until

TEST_SUITE("find_top") {

	TEST_CASE("find_top: given a simple tree and a predicate not satisfied by "
			"the root, it returns an empty optional") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'c'; };
		CHECK( !find_top<char, decltype(predicate)>(root, predicate) );
	}

	TEST_CASE("find_top: given a simple tree and a predicate satisfied by the "
			"root, it returns the root") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'a'; };
		tref expected {root};
		tref result = find_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("find_top: given a tree with two children -the right one matching "
			"the predicate-, it returns the matching node") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'c'; };
		tref expected {n('c')};
		tref result = find_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("find_top: given a tree with two children -the left one matching "
			"the predicate-, it returns the matching node") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'; };
		tref expected {n('b')};
		tref result = find_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("find_top: given a tree with two children -both matching the "
			"predicate-, it returns the first matching node") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'
					|| chtree::get(n).value == 'c'; };
		tref expected { n('b') };
		tref result = find_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("find_top: given a tree with an underlying diamond like DAG "
			"and a predicate satisfied by the bottom nodes, it returns the "
			"first matching node") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'
						|| chtree::get(n).value == 'c'
						|| chtree::get(n).value == 'd';};
		tref expected { n('b', {n('d')}) };
		tref result = find_top<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}
}

// find_top_until

TEST_SUITE("find_bottom") {

	TEST_CASE("find_bottom: given a simple tree and a predicate not satisfied by "
			"the root, it returns an empty optional") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'c'; };
		CHECK( !find_bottom<char, decltype(predicate)>(root, predicate) );
	}

	TEST_CASE("find_bottom: given a simple tree and a predicate satisfied by the "
			"root, it returns the root") {
		tref root = n('a');
		auto predicate = [](tref n) { return chtree::get(n).value == 'a'; };
		tref expected {root};
		tref result = find_bottom<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("find_bottom: given a tree with two children -the right one matching "
			"the predicate-, it returns the matching node") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'c'; };
		tref expected {n('c')};
		tref result = find_bottom<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("find_bottom: given a tree with two children -the left one matching "
			"the predicate-, it returns the matching node") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'; };
		tref expected {n('b')};
		tref result = find_bottom<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("find_bottom: given a tree with two children -both matching the "
			"predicate-, it returns the first matching node") {
		tref root = n('a', {n('b'), n('c')});
		auto predicate = [](tref n) { return chtree::get(n).value == 'b'
					|| chtree::get(n).value == 'c'; };
		tref expected = n('b');
		tref result = find_bottom<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("find_bottom: given a tree with an underlying diamond like DAG "
			"and a predicate satisfied by the bottom nodes, it returns the "
			"first matching node") {
		tref root = n('a', {n('b', {n('d')}), n('c', {n('d')})});
		auto predicate = [](tref n) {
			auto v = chtree::get(n).value;
			return v == 'b' || v == 'c' || v == 'd';};
		tref expected { n('d') };
		tref result = find_bottom<char, decltype(predicate)>(root, predicate);
		CHECK( cmp(result, expected) );
	}
}

TEST_SUITE("replace") {

	TEST_CASE("replace: given a tree and a map of replacements, it returns the tree with the replacements applied") {
		tref root = n('a');
		std::map<tref, tref>
			env = {{ n('a'), { n('b', { n('c'), n('d') }) } }};
		tref expected = n('b', { n('c'), n('d') });
		tref result = replace<char>(root, env);
		// chtree::get(root).print(std::cout << "root: ");
		// chtree::get(expected).print(std::cout << "expected: ");
		// chtree::get(result).print(std::cout << "result: ");
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("replace: given a tree and a map of replacements, it returns the tree with the replacements applied") {
		tref root = n('a', { n('a') });
		subtree_map<char, tref>
			env = {{ n('a'), { n('b', { n('c'), n('d') }) } }};
		tref expected = n('a', { n('b', { n('c'), n('d') }) });
		tref result = replace<char>(root, env);
		// chtree::get(root).print(std::cout << "root: ");
		// chtree::get(expected).print(std::cout << "expected: ");
		// chtree::get(result).print(std::cout << "result: ");
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("replace: given a tree and a map of replacements, it returns the tree with the replacements applied") {
		tref root = n('e', { n('f'), n('a'), n('g') });
		subtree_map<char, tref>
			env = {{ n('a'), { n('b', { n('c'), n('d') }) } }};
		tref expected = n('e', { n('f'), n('b', { n('c'), n('d') }), n('g') });
		tref result = replace<char>(root, env);
		// chtree::get(root).print(std::cout << "root: ");
		// chtree::get(expected).print(std::cout << "expected: ");
		// chtree::get(result).print(std::cout << "result: ");
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("replace: given a tree and a map of replacements, it returns the tree with the replacements applied") {
		tref root = n('e', { n('a'), n('a') });
		subtree_map<char, tref>
			env = {{ n('a'), { n('b', { n('c'), n('d') }) } }};
		tref expected = n('e', { n('b', { n('c'), n('d') }), n('b', { n('c'), n('d') }) });
		tref result = replace<char>(root, env);
		// chtree::get(root).print(std::cout << "root: ");
		// chtree::get(expected).print(std::cout << "expected: ");
		// chtree::get(result).print(std::cout << "result: ");
		CHECK( cmp(result, expected) );
	}


	TEST_CASE("replace: given a tree and a map of replacements, it returns the tree with the replacements applied") {
		tref root = n('a', { n('b'), n('c') });
		subtree_map<char, tref>
			env = {{ n('b'), { n('d', { n('e'), n('f') }) } }};
		tref expected = n('a', { n('d', { n('e'), n('f') }), n('c') });
		tref result = replace<char>(root, env);
		// chtree::get(root).print(std::cout << "root: ");
		// chtree::get(expected).print(std::cout << "expected: ");
		// chtree::get(result).print(std::cout << "result: ");
		CHECK( cmp(result, expected) );
	}

	TEST_CASE("replace: given a tree and a map of replacements, it returns the tree with the replacements applied") {
		tref root = n('a', { n('b'), n('c'), n('b') });
		subtree_map<char, tref>
			env = {{ n('b'), { n('d', { n('e') }) } }};
		tref expected = n('a', { n('d', { n('e') }), n('c'), n('d', { n('e') }) });
		tref result = replace<char>(root, env);
		// chtree::get(root).print(std::cout << "root: ");
		// chtree::get(expected).print(std::cout << "expected: ");
		// chtree::get(result).print(std::cout << "result: ");
		CHECK( cmp(result, expected) );
	}

}

TEST_SUITE("pattern_matcher") {

	TEST_CASE("match capture") {
		tref root {n('a', {n('b')})};
		tref pattern {n('a', {n('X')})};
		tref env {n('a', {n('X'), n('X')})};
		rule r{ chtree::geth(pattern), chtree::geth(env) };
		is_capture_predicate is_capture;
		pattern_matcher2<char, is_capture_predicate> matcher(r, is_capture);
		auto res = matcher(root);
		CHECK( res == true );
		CHECK( matcher.changes.size() == 1 );
	}
}


TEST_SUITE("apply_rule") {

	TEST_CASE("apply: given tree with one child and a environment that "
			"transform a node with one children into two, it returns the "
			"tree with the environment applied") {
		tref root {n('a', {n('b')})};
		tref pattern {n('a', {n('X')})};
		tref env {n('a', {n('X'), n('X')})};
		rule r{ chtree::geth(pattern), chtree::geth(env) };
		tref expected = n('a', {n('b'), n('b')});
		is_capture_predicate is_capture;
		auto replaced = apply_rule<char, is_capture_predicate>(r, root, is_capture) ;
		// chtree::get(replaced).print(std::cout << "replaced: ");
		// chtree::get(expected).print(std::cout << "expected: ");
		CHECK( cmp(replaced, expected) );
	}
}

// TEST_SUITE("apply_if") { }

TEST_SUITE("apply") {

	struct is_capture_predicate {

		bool operator()(const tref& n) const {
			auto v = chtree::get(n).value;
			return v == 'X' || v == 'Y' || v == 'Z';
		}
	};

	TEST_CASE("apply: given tree with one child and a environment that "
	 		"transform a node with one children into two, it returns the "
			"tree with the environment applied") {
		tref root {n('a', {n('b')})};
		tref pattern {n('a', {n('X')})};
		tref env {n('a', {n('X'), n('X')})};
		rule r{ chtree::geth(pattern), chtree::geth(env) };
		tref expected = n('a', {n('b'), n('b')});
		is_capture_predicate is_capture;
		auto replaced = apply_rule<char, is_capture_predicate>(r, root, is_capture) ;
		// chtree::get(replaced).print(std::cout << "replaced: ");
		// chtree::get(expected).print(std::cout << "expected: ");
		CHECK( cmp(replaced, expected) );
	}

	TEST_CASE("apply: given tree with one child and a environment that "
			"transform that ignore the children node and replace the root node, "
			"it returns the tree with the environment applied") {
		tref root {n('a', {n('b')})};
		tref pattern {n('a', {n('X')})};
		tref env {n('a')};
		rule r{ chtree::geth(pattern), chtree::geth(env) };
		tref expected = n('a');
		is_capture_predicate is_capture;
		auto replaced = apply_rule<char, is_capture_predicate>(r, root, is_capture) ;
		CHECK( cmp(replaced, expected) );
	}

	TEST_CASE("apply: given tree with two children and a environment that "
			"transform that swaps the children, it returns the tree with the "
			"environment applied") {
		tref root {n('a', {n('b'), n('c')})};
		tref pattern {n('a', {n('X'), n('Y')})};
		tref env {n('a', {n('Y'), n('X')})};
		rule r{ chtree::geth(pattern), chtree::geth(env) };
		tref expected = n('a', {n('c'), n('b')});
		is_capture_predicate is_capture;
		auto replaced = apply_rule<char, is_capture_predicate>(r, root, is_capture) ;
		CHECK( cmp(replaced, expected) );
	}

	TEST_CASE("apply: given tree with two children and a environment that "
			"transform that swaps the children, it returns the tree with the "
			"environment applied") {
		tref root {n('a', {n('b'), n('c', {n('d'), n('e')})})};
		tref pattern {n('a', {n('X'), n('c', {n('Y'), n('Z')})})};
		tref env {n('a', {n('Y'), n('c', {n('Z'), n('X')})})};
		rule r{ chtree::geth(pattern), chtree::geth(env) };
		tref expected = n('a', {n('d'), n('c', {n('e'), n('b')})});
		is_capture_predicate is_capture;
		auto replaced = apply_rule<char, is_capture_predicate>(r, root, is_capture) ;
		CHECK( cmp(replaced, expected) );
	}

	TEST_CASE("apply: given a tree with a diamond like DAG and a environment "
			"that breaks the diamond like shape, it returns the tree with the "
			"environment applied") {
		tref root {n('a', {n('b', {n('d')}), n('c', {n('d')})})};
		tref pattern {n('b', {n('X')})};
		tref env {n('b', {n('e')})};
		rule r{ chtree::geth(pattern), chtree::geth(env) };
		tref expected = n('a', {n('b', {n('e')}), n('c', {n('d')})});
		is_capture_predicate is_capture;
		auto replaced = apply_rule<char, is_capture_predicate>(r, root, is_capture) ;
		CHECK( cmp(replaced, expected) );
	}

	TEST_CASE("apply: given a tree with a diamond like DAG and a environment "
			"that swaps the intermediate children, it returns the tree with the "
			"environment applied") {
		tref root {n('a', {n('b', {n('d')}), n('c', {n('d')})})};
		tref pattern {n('a', {n('X'), n('Y')})};
		tref env {n('a', {n('Y'), n('X')})};
		rule r{ chtree::geth(pattern), chtree::geth(env) };
		tref expected = n('a', {n('c', {n('d')}), n('b', {n('d')})});
		is_capture_predicate is_capture;
		auto replaced = apply_rule<char, is_capture_predicate>(r, root, is_capture);
		CHECK( cmp(replaced, expected) );
	}
}

enum class print_deep_node : uint32_t {};

std::ostream& operator<<(std::ostream& os, print_deep_node v) {
	return os << static_cast<uint32_t>(v);
}

// Checks each line of a printed chain: line k has k tabs and the value
// depth - 1 - k. It keeps no copy of the text.
struct print_check_buf : std::streambuf {
	explicit print_check_buf(size_t depth) : depth(depth) {
		setp(buf, buf + sizeof buf);
	}
	size_t depth, lines = 0, bad = 0, tabs = 0;
	uint64_t value = 0;
	char buf[4096];
	void scan() {
		for (char* c = pbase(); c != pptr(); ++c) {
			if (*c == '\t') ++tabs;
			else if (*c != '\n') value = value * 10 + uint64_t(*c - '0');
			else {
				if (tabs != lines || value != depth - 1 - lines) ++bad;
				++lines, tabs = 0, value = 0;
			}
		}
		setp(buf, buf + sizeof buf);
	}
	int overflow(int c) override {
		scan();
		if (c != traits_type::eof()) *pptr() = char(c), pbump(1);
		return 0;
	}
	int sync() override { return scan(), 0; }
};

TEST_SUITE("print") {

	TEST_CASE("print: given a chain 10000 levels deep, it prints each level "
		"on its own line with one more tab")
	{
		using N = print_deep_node;
		using tree = lcrs_tree<N>;
		// the text grows with the square of the depth
		constexpr uint32_t depth = 10000;
		tref t = tree::get(N{ 0 });
		for (uint32_t i = 1; i < depth; ++i) t = tree::get(N{ i }, t);
		print_check_buf buf(depth);
		std::ostream os(&buf);
		tree::get(t).print(os);
		os.flush();
		CHECK( buf.lines == depth );
		CHECK( buf.bad == 0 );
	}
}

// Each gc case has a node type of its own, so its intern map holds only its
// own nodes and no other case sees a gc.
enum class gc_deep_node : uint32_t {};
enum class gc_wide_node : uint32_t {};
enum class gc_pause_node : uint32_t {};
enum class gc_handle_node : uint32_t {};
enum class gc_parent_node : uint32_t {};
enum class gc_keep_node : uint32_t {};
enum class gc_cache_node : uint32_t {};
enum class gc_set_node : uint32_t {};
enum class gc_deep_value_node : uint32_t {};
enum class gc_lock_node : uint32_t {};
enum class gc_reuse_node : uint32_t {};
enum class gc_rehandle_node : uint32_t {};
enum class gc_text_tag : uint32_t {};
enum class gc_threads_node : uint32_t {};

// handled() is not public, so the test reads it through a derived type
template <typename N>
struct store_of : bintree<N> {
	using bintree<N>::handled;
};

TEST_SUITE("gc") {

	constexpr uint32_t gc_size = 1000000;

	TEST_CASE("gc: given a tree 1000000 levels deep held by a handle, it "
		"keeps the tree and frees the nodes outside it")
	{
		using N = gc_deep_node;
		using tree = lcrs_tree<N>;
		tref t = tree::get(N{ 0 });
		for (uint32_t i = 1; i < gc_size; ++i) t = tree::get(N{ i }, t);
		htref h = tree::geth(t);
		for (uint32_t i = 0; i < 10; ++i) tree::get(N{ gc_size + i });
		CHECK( bintree<N>::node_count() == gc_size + 10 );
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == gc_size );
		uint32_t level = gc_size;
		for (tref c = h->get(); c != nullptr; c = tree::get(c).l)
			if (tree::get(c).value != N{ --level }) break;
		CHECK( level == 0 );
	}

	TEST_CASE("gc: given a node with 1000000 children held by a handle, it "
		"keeps the sibling chain and frees the unplaced children")
	{
		using N = gc_wide_node;
		using tree = lcrs_tree<N>;
		trefs ch;
		ch.reserve(gc_size);
		for (uint32_t i = 0; i < gc_size; ++i) ch.push_back(tree::get(N{ i }));
		htref h = tree::geth(tree::get(N{ gc_size }, ch));
		// the chain copies each child but the last with its right sibling
		CHECK( bintree<N>::node_count() == 2 * size_t{ gc_size } );
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == size_t{ gc_size } + 1 );
		CHECK( tree::get(h).children_size() == gc_size );
	}

	TEST_CASE("gc: inside an open gc_pause, gc frees nothing") {
		using N = gc_pause_node;
		using tree = lcrs_tree<N>;
		htref h = tree::geth(tree::get(N{ 0 }, tree::get(N{ 1 })));
		tree::get(N{ 2 });
		CHECK( bintree<N>::node_count() == 3 );
		{
			typename bintree<N>::gc_pause pause;
			bintree<N>::gc();
			CHECK( bintree<N>::node_count() == 3 );
			std::unordered_set<tref> keep;
			bintree<N>::gc(keep);
			CHECK( bintree<N>::node_count() == 3 );
		}
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 2 );
		CHECK( tree::get(h).children_size() == 1 );
	}

	TEST_CASE("gc: a node lives while it has a handle, and a new handle "
		"after the collection keeps it again")
	{
		using N = gc_handle_node;
		using tree = lcrs_tree<N>;
		htref h = tree::geth(tree::get(N{ 0 }));
		tree::get(N{ 1 });
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 1 );
		tref t = h->get();
		h.reset();
		// a second handle of the same node before the next collection
		h = tree::geth(t);
		CHECK( h->get() == t );
		h.reset();
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 0 );
		h = tree::geth(tree::get(N{ 2 }));
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 1 );
		h.reset();
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 0 );
	}

	TEST_CASE("gc: with tree-lock on, a handle keeps its node and the "
		"collection frees the others")
	{
		using N = gc_lock_node;
		using tree = lcrs_tree<N>;
		tree_store_lock = true;
		htref h = tree::geth(tree::get(N{ 0 }, tree::get(N{ 1 })));
		tree::get(N{ 2 });
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 2 );
		h.reset();
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 0 );
		tree_store_lock = false;
	}

	TEST_CASE("gc: a handle of a parent keeps its children, and they go "
		"when the handle expires")
	{
		using N = gc_parent_node;
		using tree = lcrs_tree<N>;
		tref c = tree::get(N{ 1 }, tree::get(N{ 2 }));
		htref ch = tree::geth(c);
		htref h = tree::geth(tree::get(N{ 0 }, c));
		ch.reset();
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 3 );
		CHECK( tree::get(h).first() == c );
		h.reset();
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 0 );
	}

	TEST_CASE("gc(keep): a node in keep stays, and keep gets every node "
		"that stays")
	{
		using N = gc_keep_node;
		using tree = lcrs_tree<N>;
		htref h = tree::geth(tree::get(N{ 0 }, tree::get(N{ 1 })));
		tref k = tree::get(N{ 2 }, tree::get(N{ 3 }));
		tree::get(N{ 4 });
		std::unordered_set<tref> keep{ k };
		bintree<N>::gc(keep);
		CHECK( bintree<N>::node_count() == 4 );
		CHECK( keep.size() == 4 );
		CHECK( keep.contains(h->get()) );
		CHECK( keep.contains(tree::get(h).first()) );
		CHECK( keep.contains(k) );
		CHECK( keep.contains(tree::get(k).first()) );
		// nothing to free, so keep stays as the caller gave it
		std::unordered_set<tref> again{ k };
		bintree<N>::gc(again);
		CHECK( again.size() == 1 );
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 2 );
	}

	TEST_CASE("gc: a cache value stays while its key stays, and the entry "
		"goes with the key")
	{
		using N = gc_cache_node;
		using tree = lcrs_tree<N>;
		using cache_t = std::unordered_map<tref, tref>;
		static cache_t& cache = bintree<N>::create_cache<cache_t>();
		tref key = tree::get(N{ 0 });
		tref value = tree::get(N{ 1 }, tree::get(N{ 2 }));
		tref dead = tree::get(N{ 3 });
		cache.emplace(key, value);
		cache.emplace(dead, tree::get(N{ 4 }));
		htref h = tree::geth(key);
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 3 );
		CHECK( cache.size() == 1 );
		CHECK( cache.at(key) == value );
		CHECK( tree::get(value).first() == tree::get(N{ 2 }) );
		h.reset();
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 0 );
		CHECK( cache.empty() );
	}

	TEST_CASE("gc: a callback that takes the set gets every node that stays") {
		using N = gc_set_node;
		using tree = lcrs_tree<N>;
		std::unordered_set<tref> seen;
		size_t calls = 0;
		bintree<N>::gc_callbacks.push_back(
			[&](const std::unordered_set<tref>& kept) {
				seen = kept, ++calls;
			});
		htref h = tree::geth(tree::get(N{ 0 }, tree::get(N{ 1 })));
		tree::get(N{ 2 });
		bintree<N>::gc();
		CHECK( calls == 1 );
		CHECK( seen == std::unordered_set<tref>{ h->get(),
			tree::get(h).first() } );
		// a caller can give the set itself, or no node at all
		for (const auto& cb : bintree<N>::gc_callbacks) cb({});
		CHECK( seen.empty() );
		std::unordered_set<tref> one{ h->get() };
		for (const auto& cb : bintree<N>::gc_callbacks) cb(one);
		CHECK( seen == one );
		bintree<N>::gc_callbacks.clear();
	}

	TEST_CASE("gc: a cache value that is a tree 1000000 levels deep stays "
		"with its key")
	{
		using N = gc_deep_value_node;
		using tree = lcrs_tree<N>;
		using cache_t = std::unordered_map<tref, tref>;
		static cache_t& cache = bintree<N>::create_cache<cache_t>();
		tref t = tree::get(N{ 0 });
		for (uint32_t i = 1; i < gc_size; ++i) t = tree::get(N{ i }, t);
		tref key = tree::get(N{ gc_size });
		cache.emplace(key, t);
		htref h = tree::geth(key);
		tree::get(N{ gc_size + 1 });
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == size_t{ gc_size } + 1 );
		CHECK( cache.at(key) == t );
		h.reset();
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 0 );
	}

	TEST_CASE("gc: the slots that gc frees go to the next new nodes, and the "
		"store does not grow")
	{
		using N = gc_reuse_node;
		using tree = lcrs_tree<N>;
		constexpr uint32_t count = 1000;
		tref t = tree::get(N{ 0 });
		for (uint32_t i = 1; i < count; ++i) t = tree::get(N{ i }, t);
		htref h = tree::geth(t);
		const auto full = bintree<N>::store_stats();
		CHECK( full.entries == count );
		CHECK( full.capacity >= count );
		CHECK( full.free == 0 );
		h.reset();
		bintree<N>::gc();
		const auto freed = bintree<N>::store_stats();
		CHECK( freed.entries == 0 );
		CHECK( freed.free == count );
		CHECK( freed.capacity == full.capacity );
		std::vector<tref> made;
		tref u = tree::get(N{ count });
		made.push_back(u);
		for (uint32_t i = 1; i < count; ++i)
			made.push_back(u = tree::get(N{ count + i }, u));
		const auto again = bintree<N>::store_stats();
		CHECK( again.entries == count );
		CHECK( again.capacity == full.capacity );
		CHECK( again.chunks == full.chunks );
		CHECK( again.free == 0 );
		// a node in a reused slot has its own value, children and hash
		for (uint32_t i = 0; i < count; ++i) {
			const auto& b = bintree<N>::get(made[i]);
			CHECK( b.value == N{ count + i } );
			CHECK( b.l == (i ? made[i - 1] : nullptr) );
			CHECK( b.r == nullptr );
			const tref same = i ? tree::get(N{ count + i }, made[i - 1])
				: tree::get(N{ count });
			CHECK( same == made[i] );
		}
		CHECK( bintree<N>::store_stats().entries == count );
		size_t distinct = 0, largest = 0, values = 0, pairs = 0, leaves = 0;
		size_t stale = 0, largest_stale = 0;
		std::array<size_t, 5> sizes{}, triples{};
		std::uint64_t largest_hash = 0;
		bintree<N>::hash_group_stats(distinct, largest, sizes, triples,
			values, pairs, leaves, stale, largest_hash, largest_stale);
		CHECK( stale == 0 );
	}

	TEST_CASE("gc: a node in a reused slot has no handle of the old node") {
		using N = gc_rehandle_node;
		using tree = lcrs_tree<N>;
		tref old = tree::get(N{ 0 });
		htref h = tree::geth(old);
		CHECK( h.use_count() == 1 );
		h.reset();
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 0 );
		// the free list gives the last freed slot first
		tref fresh = tree::get(N{ 1 });
		CHECK( fresh == old );
		CHECK( bintree<N>::get(fresh).value == N{ 1 } );
		htref g = tree::geth(fresh);
		CHECK( g.use_count() == 1 );
		CHECK( g->get() == fresh );
		const auto& hs = store_of<N>::handled();
		std::set<const void*> seen(hs.begin(), hs.end());
		CHECK( seen.size() == hs.size() );
		// the handle of the new node is a root of the next gc
		CHECK( hs.size() == 1 );
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 1 );
		g.reset();
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 0 );
	}

	TEST_CASE("gc: a freed node with a std::string value frees its string") {
		using N = std::pair<gc_text_tag, std::string>;
		using tree = lcrs_tree<N>;
		// longer than the short string buffer, so each value allocates
		const std::string text(64, 'x');
		auto value = [&text](uint32_t i) {
			return N{ gc_text_tag{ i }, text + std::to_string(i) };
		};
		tref t = tree::get(value(0));
		for (uint32_t i = 1; i < 100; ++i) t = tree::get(value(i), t);
		htref h = tree::geth(t);
		h.reset();
		bintree<N>::gc();
		CHECK( bintree<N>::store_stats().free == 100 );
		// the new nodes take the slots of the freed nodes
		tref u = tree::get(value(100));
		for (uint32_t i = 101; i < 200; ++i) u = tree::get(value(i), u);
		CHECK( bintree<N>::store_stats().free == 0 );
		CHECK( bintree<N>::get(u).value.second == text + "199" );
		htref g = tree::geth(u);
		g.reset();
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == 0 );
	}

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
	TEST_CASE("get: with tree-lock on, four threads that make the same nodes "
		"get the same trefs")
	{
		using N = gc_threads_node;
		using tree = lcrs_tree<N>;
		constexpr uint32_t count = 10000;
		tree_store_lock = true;
		const size_t before = bintree<N>::node_count();
		std::array<std::vector<tref>, 4> made;
		std::vector<std::thread> threads;
		for (auto& m : made)
			threads.emplace_back([&m] {
				typename bintree<N>::gc_pause pause;
				tref t = nullptr;
				for (uint32_t i = 0; i < count; ++i)
					m.push_back(t = t ? tree::get(N{ i }, t)
						: tree::get(N{ i }));
			});
		for (auto& t : threads) t.join();
		for (size_t k = 1; k != made.size(); ++k)
			CHECK( made[k] == made[0] );
		CHECK( bintree<N>::node_count() == before + count );
		bintree<N>::gc();
		CHECK( bintree<N>::node_count() == before );
		tree_store_lock = false;
	}

	TEST_CASE("gc_pause: a pause waits while the gc holds the lock") {
		using N = gc_pause_node;
		// a store without the lock serves one thread only
		tree_store_lock = true;
		std::atomic<bool> opened{ false };
		std::thread t;
		{
			std::unique_lock lock(bintree<N>::mutex());
			t = std::thread([&opened] {
				typename bintree<N>::gc_pause pause;
				opened = true;
			});
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
			CHECK_FALSE( opened.load() );
		}
		t.join();
		CHECK( opened.load() );
		CHECK( bintree<N>::gc_pause_depth.load() == 0 );
		tree_store_lock = false;
	}
#endif
}

// A node type of its own, so the counts of these cases see no other node.
enum class tree_lock_node : uint32_t {};

TEST_SUITE("tree-lock option") {

	TEST_CASE("tree-lock is off by default") {
		options_repository repo;
		CHECK_FALSE( tree_store_lock );
		CHECK( bind_tree_options(repo).has_value() );
		CHECK_FALSE( repo.get<bool>("tree-lock") );
		CHECK_FALSE( tree_store_lock );
	}

	TEST_CASE("a write of tree-lock by name sets the switch") {
		options_repository repo;
		CHECK( bind_tree_options(repo).has_value() );
		// a second call for the same repository binds nothing again
		CHECK( bind_tree_options(repo).has_value() );
		CHECK( repo.set_text("tree-lock", "on").has_value() );
		CHECK( tree_store_lock );
		CHECK( repo.get<bool>("tree-lock") );
		CHECK( repo.set_text("tree-lock", "off").has_value() );
		CHECK_FALSE( tree_store_lock );
	}

	TEST_CASE("a lookup finds a node and adds a new one in both modes") {
		using N = tree_lock_node;
		using tree = lcrs_tree<N>;
		for (bool locked : { false, true }) {
			CAPTURE(locked);
			tree_store_lock = locked;
			const uint32_t base = locked ? 10 : 0;
			const size_t before = bintree<N>::node_count();
			tref a = tree::get(N{ base });
			CHECK( bintree<N>::node_count() == before + 1 );
			CHECK( tree::get(N{ base }) == a );
			CHECK( bintree<N>::node_count() == before + 1 );
			tref b = tree::get(N{ base + 1 }, a);
			CHECK( b != a );
			CHECK( tree::get(N{ base + 1 }, a) == b );
			CHECK( tree::get(b).first() == a );
			CHECK( bintree<N>::node_count() == before + 2 );
		}
		tree_store_lock = false;
	}

	// a wasm build with no pthreads aborts when a thread starts
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
	TEST_CASE("a thread that binds tree-lock exits") {
		bool bound = false;
		std::thread([&bound] {
			options_repository& repo = options();
			bound = bind_tree_options(repo).has_value();
			// the exit destroys repo after the later thread locals
		}).join();
		CHECK( bound );
	}
#endif
}

// A node type of its own, so the index holds only the nodes of this case.
enum class index_growth_node : uint32_t {};

struct index_growth_store : bintree<index_growth_node> {
	using bintree<index_growth_node>::M;
};

enum class index_border_node : uint32_t {};

struct index_border_store : bintree<index_border_node> {
	using bintree<index_border_node>::M;
};

enum class index_marked_node : uint32_t {};

struct index_marked_store : bintree<index_marked_node> {
	using bintree<index_marked_node>::M;
	using bintree<index_marked_node>::S;
};

enum class slot_reuse_node : uint32_t {};

struct slot_reuse_store : bintree<slot_reuse_node> {
	using bintree<slot_reuse_node>::S;
};

TEST_SUITE("node index") {

	TEST_CASE("a failed allocation in a node insert keeps the index usable"
		* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
		using N = index_growth_node;
		using tree = lcrs_tree<N>;
		const tref first = tree::get(N{ 0 });
		size_t failures = 0;
		for (uint32_t v = 1; v < 5000; ++v) {
			INFO((std::string("node value ") + std::to_string(v)));
			bool failed = false;
			// fail the first, the second or the third allocation of the insert
			for (std::size_t nth = 1; nth <= 3; ++nth) {
				failed = false;
				{
					allocation_scope allocations(nth);
					try { tree::get(N{ v }); }
					catch (const std::bad_alloc&) { failed = true; }
				}
				if (!failed) break;
				++failures;
				// a node that the failed insert destroyed is not in the index
				REQUIRE( bintree<N>::node_count() == v );
				const auto& index = index_growth_store::M();
				for (const auto& x : index)
					REQUIRE( index.find(x.first) != index.end() );
				REQUIRE( tree::get(N{ 0 }) == first );
			}
			tref t = tree::get(N{ v });
			REQUIRE( tree::get(t).value == N{ v } );
			REQUIRE( bintree<N>::node_count() == size_t{ v } + 1 );
		}
		CHECK( failures > 0 );
	}

	TEST_CASE("a failed allocation at the exact capacity of the index"
		* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
		using N = index_border_node;
		using tree = lcrs_tree<N>;
		const auto capacity = [] {
			const auto& index = index_border_store::M();
			return static_cast<size_t>(static_cast<float>(
				index.bucket_count()) * index.max_load_factor());
		};
		uint32_t v = 0;
		while (v < 1000 || index_border_store::M().size() < capacity())
			tree::get(N{ v++ });
		REQUIRE( index_border_store::M().size() == capacity() );
		const tref first = tree::get(N{ 0 });
		size_t failures = 0;
		// fail each allocation of the next insert in turn, up to its success
		for (std::size_t nth = 1; nth <= 16; ++nth) {
			INFO((std::string("failed allocation ") + std::to_string(nth)));
			bool failed = false;
			{
				allocation_scope allocations(nth);
				try { tree::get(N{ v }); }
				catch (const std::bad_alloc&) { failed = true; }
			}
			if (!failed) break;
			++failures;
			REQUIRE( bintree<N>::node_count() == v );
			const auto& index = index_border_store::M();
			for (const auto& x : index)
				REQUIRE( index.find(x.first) != index.end() );
			REQUIRE( tree::get(N{ 0 }) == first );
		}
		CHECK( failures > 0 );
		tref t = tree::get(N{ v });
		REQUIRE( tree::get(t).value == N{ v } );
		REQUIRE( bintree<N>::node_count() == size_t{ v } + 1 );
	}

	TEST_CASE("a marked index gives its nodes to a read and to the next write"
		* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
		using N = index_marked_node;
		using tree = lcrs_tree<N>;
		auto& s = index_marked_store::S();
		const auto capacity = [] {
			const auto& index = index_marked_store::M();
			return static_cast<size_t>(static_cast<float>(
				index.bucket_count()) * index.max_load_factor());
		};
		uint32_t v = 0;
		while (v < 1000 || index_marked_store::M().size() < capacity())
			tree::get(N{ v++ });
		const tref first = tree::get(N{ 0 });
		// each allocation fails, so the growth and the rebuild of the
		// index after it fail
		bool failed = false;
		fail_on_new = true;
		try { tree::get(N{ v }); }
		catch (const std::bad_alloc&) { failed = true; }
		fail_on_new = false;
		REQUIRE( failed );
		REQUIRE( s.index_marked );
		CHECK( index_marked_store::M().empty() );
		CHECK( s.pending.size() == v );
		CHECK( bintree<N>::node_count() == v );
		// the rebuild of the next write can fail too, and the nodes stay
		failed = false;
		fail_on_new = true;
		try { tree::get(N{ v }); }
		catch (const std::bad_alloc&) { failed = true; }
		fail_on_new = false;
		REQUIRE( failed );
		REQUIRE( s.index_marked );
		CHECK( bintree<N>::node_count() == v );
		// a read of a node finds the node of the store again
		CHECK( tree::get(N{ 0 }) == first );
		REQUIRE_FALSE( s.index_marked );
		CHECK( s.pending.empty() );
		const auto& index = index_marked_store::M();
		CHECK( index.size() == v );
		for (const auto& x : index)
			REQUIRE( index.find(x.first) != index.end() );
		// the next write adds a node
		tref t = tree::get(N{ v });
		REQUIRE( tree::get(t).value == N{ v } );
		CHECK( bintree<N>::node_count() == size_t{ v } + 1 );
	}

	TEST_CASE("a reuse of a collected slot allocates nothing"
		* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
		using N = slot_reuse_node;
		using tree = lcrs_tree<N>;
		auto& s = slot_reuse_store::S();
		tree::get(N{ 0 });
		bintree<N>::gc();
		REQUIRE( bintree<N>::node_count() == 0 );
		REQUIRE( s.free_slots.size() == 1 );
		REQUIRE( s.free_slots.size() == s.free_slots.capacity() );
		bool failed = false;
		tref t = nullptr;
		fail_on_new = true;
		try { t = tree::get(N{ 1 }); }
		catch (const std::bad_alloc&) { failed = true; }
		fail_on_new = false;
		REQUIRE_FALSE( failed );
		CHECK( tree::get(t).value == N{ 1 } );
		CHECK( bintree<N>::node_count() == 1 );
		CHECK( s.free_slots.empty() );
	}
}
