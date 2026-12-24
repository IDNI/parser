// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <iostream>
#include <optional>
#include <string>
#include "utility/repl.h"

// Record every submission, including the one asking for a continuation.
struct evaluator {
	idni::repl<evaluator>* r = nullptr;
	std::optional<int> eval(const std::string& text) {
		std::cout << '[' << text << ']';
		if (text == "more") return 2;
		return text == "quit" ? 1 : 0;
	}
};

int main() {
	evaluator eval;
	idni::repl<evaluator> reader(eval, "", "");
	reader.echo = false;
	return reader.run();
}
