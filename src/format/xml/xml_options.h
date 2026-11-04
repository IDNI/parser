// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__XML_OPTIONS_H__
#define __IDNI__PARSER__FORMAT__XML_OPTIONS_H__

#include "../../utility/options.h"

namespace idni::format::xml {

struct read_options;

// The reader reads input from outside, so entity expansion has a limit by
// default. A caller can set 0 for no limit.
inline constexpr size_t default_max_entity_expansion = 16777216;

// A chain of nested relative xml:base values makes bases that grow with the
// depth, so their total length has a limit. A caller can set 0 for no limit.
inline constexpr size_t default_max_base_bytes = 16777216;

inline const option_set& xml_option_set() {
	static const option_set v = { .options = {
		{ "xml-keep-comments", "xml", false,
			"keep comments and processing instructions in the tree" },
		{ "xml-max-depth", "xml", size_t(0),
			"maximum element nesting depth (0 = unlimited)" },
		{ "xml-max-entity-expansion", "xml", default_max_entity_expansion,
			"maximum bytes that entity references include (0 = unlimited)" },
		{ "xml-max-base-bytes", "xml", default_max_base_bytes,
			"maximum total bytes of the resolved base IRIs (0 = unlimited)" },
		{ "xml-max-input", "xml", size_t(0),
			"maximum input size in bytes (0 = unlimited)" },
	} };
	return v;
}

diagnostics::result<void> ensure_xml_options_declared();
read_options merge_xml_read_options(const read_options& caller);

} // namespace idni::format::xml

#endif // __IDNI__PARSER__FORMAT__XML_OPTIONS_H__
