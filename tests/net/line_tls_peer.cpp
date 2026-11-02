// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "line_tls_peer.h"

#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
	if (argc != 4 || (std::string_view(argv[1]) != "echo"
		&& std::string_view(argv[1]) != "handshake"
		&& std::string_view(argv[1]) != "stall"))
	{
		std::cerr << "usage: line_tls_peer echo|handshake|stall certificate key\n";
		return 1;
	}
	line_tls_test::line_tls_peer peer(argv[2], argv[3]);
	if (peer.error) {
		std::cerr << "peer setup failed: " << peer.error.message() << '\n';
		return 1;
	}
	std::cout << peer.port() << std::endl;
	peer.start(argv[1]);
	peer.wait();
	std::cerr << "TLS version: " << peer.version << "\nSNI: "
		<< (peer.sni.empty() ? "<none>" : peer.sni) << '\n';
	if (peer.error) {
		std::cerr << "peer connection failed: " << peer.error.message() << '\n';
		return 1;
	}
	return 0;
}
