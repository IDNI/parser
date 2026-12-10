#!/usr/bin/env python3
# To view the license please visit
# https://github.com/IDNI/parser/blob/main/LICENSE.md

"""Generate Unicode table headers from the Unicode Character Database (UCD).

The first header holds a two-stage lookup table that maps each code point to
a bitmask of the 12 <cctype> classes. The second holds a two-stage table of
the digit value, the space and the printable properties, and the lowercase
mappings and the uppercase mappings. The third holds a two-stage table of the
Bidi_Class of each code point. The fourth header holds the tables for
canonical normalization. The fifth holds the IDNA mapping table of UTS #46,
and the sixth a two-stage table of the Joining_Type of each code point. Do
not edit the headers by hand: change this script and run it again.
"""

import argparse
import os
import re
import shutil
import sys
import urllib.request
from pathlib import Path

UNICODE_VERSION = "17.0.0"
UCD_URL = "https://www.unicode.org/Public/{version}/ucd/{name}"
UCD_FILES = ("UnicodeData.txt", "DerivedCoreProperties.txt", "PropList.txt",
	"SpecialCasing.txt", "extracted/DerivedNumericType.txt",
	"extracted/DerivedBidiClass.txt", "extracted/DerivedCombiningClass.txt",
	"extracted/DerivedJoiningType.txt",
	"DerivedNormalizationProps.txt", "NormalizationTest.txt", "ReadMe.txt")
# UTS #46 publishes its data outside the UCD folder. Unicode 17.0.0 moved it
# from Public/idna/<version>/ to Public/<version>/idna/.
IDNA_FILE = "idna/IdnaMappingTable.txt"
IDNA_TEST_FILE = "idna/IdnaTestV2.txt"
IDNA_FILES = (IDNA_FILE, IDNA_TEST_FILE)
IDNA_URL = "https://www.unicode.org/Public/{version}/idna/{name}"
IDNA_URL_BEFORE_17 = "https://www.unicode.org/Public/idna/{version}/{name}"

ROOT = Path(__file__).resolve().parents[2]


def default_output_paths(version):
	base = ROOT / "src" / "utility" / "unicode" / version
	return (base / "charclasses_unicode.generated.h",
		base / "unicode_properties.generated.h",
		base / "bidi_class.generated.h",
		base / "normalization.generated.h",
		base / "idna_mapping.generated.h",
		base / "joining_type.generated.h")

MAX_CP = 0x110000
BLOCK_SIZE = 256
SBase, LBase, VBase, TBase = 0xAC00, 0x1100, 0x1161, 0x11A7
LCount, VCount, TCount = 19, 21, 28
NCount = VCount * TCount
SCount = LCount * NCount

UNICODE_LICENSE_URL = "https://www.unicode.org/license.txt"

UC_ALPHA = 1 << 0
UC_UPPER = 1 << 1
UC_LOWER = 1 << 2
UC_DIGIT = 1 << 3
UC_XDIGIT = 1 << 4
UC_ALNUM = 1 << 5
UC_SPACE = 1 << 6
UC_BLANK = 1 << 7
UC_CNTRL = 1 << 8
UC_PUNCT = 1 << 9
UC_GRAPH = 1 << 10
UC_PRINT = 1 << 11

# ASCII and fullwidth A-F and a-f
XDIGIT_EXTRA = frozenset(
	list(range(0x41, 0x47)) + list(range(0x61, 0x67)) +
	list(range(0xFF21, 0xFF27)) + list(range(0xFF41, 0xFF47)))

NO_GLYPH_CATEGORIES = frozenset(("Cn", "Cs", "Cf", "Zl", "Zp"))


def default_cache_dir():
	base = os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache"
	return Path(base) / "idni-ucd"


def idna_url(version, name):
	major = int(version.split(".", 1)[0])
	return (IDNA_URL if major >= 17 else IDNA_URL_BEFORE_17).format(
		version=version, name=Path(name).name)


def download_ucd(version, cache_dir):
	target = Path(cache_dir) / version
	target.mkdir(parents=True, exist_ok=True)
	urls = [(name, UCD_URL.format(version=version, name=name))
		for name in UCD_FILES]
	urls.extend((name, idna_url(version, name)) for name in IDNA_FILES)
	for name, url in urls:
		path = target / name
		if path.is_file():
			continue
		print(f"downloading {url}", file=sys.stderr)
		path.parent.mkdir(parents=True, exist_ok=True)
		# A partial download must not look like a cached file.
		tmp = path.with_suffix(".part")
		with urllib.request.urlopen(url) as response, open(tmp, "wb") as out:
			out.write(response.read())
		tmp.replace(path)
	return target


def data_lines(path):
	with open(path, encoding="utf-8") as f:
		for line in f:
			line = line.split("#", 1)[0].strip()
			if line:
				yield line


def parse_unicode_data(path):
	"""Return a dict that maps a code point to its General Category."""
	gc = {}
	first = None
	for line in data_lines(path):
		fields = line.split(";")
		cp, name, cat = int(fields[0], 16), fields[1], fields[2]
		if name.endswith(", First>"):
			first = cp
			continue
		if name.endswith(", Last>"):
			for c in range(first, cp + 1):
				gc[c] = cat
			first = None
			continue
		gc[cp] = cat
	return gc


def parse_unicode_fields(path):
	"""Return a dict that maps a code point to its UnicodeData.txt fields.
	A First/Last range gives each code point of the range its fields."""
	fields_of = {}
	first = None
	for line in data_lines(path):
		fields = line.split(";")
		cp, name = int(fields[0], 16), fields[1]
		if name.endswith(", First>"):
			first = cp
			continue
		if name.endswith(", Last>"):
			for c in range(first, cp + 1):
				fields_of[c] = fields
			first = None
			continue
		fields_of[cp] = fields
	return fields_of


def parse_special_casing(path):
	"""Return two dicts that map a code point to its unconditional full
	lowercase and uppercase mappings, each a tuple of code points."""
	lower, upper = {}, {}
	for line in data_lines(path):
		fields = [f.strip() for f in line.split(";")]
		# A condition field (for example Final_Sigma) makes a sixth field.
		if len(fields) != 5 or fields[4]:
			continue
		cp = int(fields[0], 16)
		lower[cp] = tuple(int(c, 16) for c in fields[1].split())
		upper[cp] = tuple(int(c, 16) for c in fields[3].split())
	return lower, upper


def parse_range_file(path):
	"""Return a dict that maps a property name to a set of code points."""
	props = {}
	for line in data_lines(path):
		fields = [f.strip() for f in line.split(";")]
		# Lines with a value field (for example InCB) are not binary properties.
		if len(fields) != 2:
			continue
		cps, name = fields
		lo, _, hi = cps.partition("..")
		lo = int(lo, 16)
		hi = int(hi, 16) if hi else lo
		props.setdefault(name, set()).update(range(lo, hi + 1))
	return props


VERSIONED_FILES = ("PropList.txt", "DerivedCoreProperties.txt",
	"SpecialCasing.txt", "extracted/DerivedNumericType.txt",
	"extracted/DerivedBidiClass.txt", "DerivedNormalizationProps.txt",
	"extracted/DerivedCombiningClass.txt", "NormalizationTest.txt",
	"extracted/DerivedJoiningType.txt")
# UnicodeData.txt has no version line, so ReadMe.txt of the same folder
# gives its version.
README_VERSION = re.compile(r"for Version (\S+) of the Unicode Standard")
IDNA_VERSION = re.compile(r"^# Version: (\S+)$", re.MULTILINE)


def check_ucd_version(ucd_dir, version):
	"""Return an error message when a file is missing or its version
	differs, else None."""
	for name in UCD_FILES + IDNA_FILES:
		path = Path(ucd_dir) / name
		if not path.is_file():
			return f"{path}: the file is missing"
	for name in IDNA_FILES:
		idna = Path(ucd_dir) / name
		match = IDNA_VERSION.search(idna.read_text(encoding="utf-8"))
		if not match or match.group(1) != version:
			found = match.group(1) if match else "missing"
			return (f"{idna}: the version line is '{found}', "
				f"expected '# Version: {version}'")
	readme = Path(ucd_dir) / "ReadMe.txt"
	match = README_VERSION.search(readme.read_text(encoding="utf-8"))
	if not match:
		return f"{readme}: no line 'for Version <version> of the Unicode Standard'"
	if match.group(1) != version:
		return (f"{readme}: the version is '{match.group(1)}', "
			f"expected '{version}' for --unicode-version {version}")
	for name in VERSIONED_FILES:
		path = Path(ucd_dir) / name
		with open(path, encoding="utf-8") as f:
			first = f.readline().strip()
		stem = Path(name).stem
		expected = f"# {stem}-{version}.txt"
		if first != expected:
			return (f"{path}: the first line is '{first}', "
				f"expected '{expected}' for --unicode-version {version}")
	return None


def read_ucd(ucd_dir):
	ucd_dir = Path(ucd_dir)
	gc = parse_unicode_data(ucd_dir / "UnicodeData.txt")
	derived = parse_range_file(ucd_dir / "DerivedCoreProperties.txt")
	proplist = parse_range_file(ucd_dir / "PropList.txt")
	return gc, derived, proplist


# The Bidi_Class values in the order of UAX #9 table 4: the short name of
# the data lines and the long name of the @missing lines. The index is the
# value of the generated table and of the C++ enum bidi_class.
BIDI_CLASSES = (
	("L", "Left_To_Right"), ("R", "Right_To_Left"), ("AL", "Arabic_Letter"),
	("EN", "European_Number"), ("ES", "European_Separator"),
	("ET", "European_Terminator"), ("AN", "Arabic_Number"),
	("CS", "Common_Separator"), ("NSM", "Nonspacing_Mark"),
	("BN", "Boundary_Neutral"), ("B", "Paragraph_Separator"),
	("S", "Segment_Separator"), ("WS", "White_Space"),
	("ON", "Other_Neutral"), ("LRE", "Left_To_Right_Embedding"),
	("LRO", "Left_To_Right_Override"), ("RLE", "Right_To_Left_Embedding"),
	("RLO", "Right_To_Left_Override"), ("PDF", "Pop_Directional_Format"),
	("LRI", "Left_To_Right_Isolate"), ("RLI", "Right_To_Left_Isolate"),
	("FSI", "First_Strong_Isolate"), ("PDI", "Pop_Directional_Isolate"),
)
BIDI_INDEX = {name: i for i, names in enumerate(BIDI_CLASSES)
	for name in names}
BIDI_MISSING = re.compile(
	r"#\s*@missing:\s*([0-9A-Fa-f]+)\.\.([0-9A-Fa-f]+)\s*;\s*(\w+)")


def parse_bidi_class(path):
	return parse_enumerated(path, BIDI_INDEX)


def parse_enumerated(path, index):
	"""Return the @p index value of each code point and the default of
	the whole range. data_lines() drops the @missing comments, so they are
	read first. A later line wins, so a data line wins over a default."""
	classes = [None] * MAX_CP
	default = None
	with open(path, encoding="utf-8") as f:
		for line in f:
			m = BIDI_MISSING.match(line.strip())
			if not m:
				continue
			lo, hi = int(m.group(1), 16), int(m.group(2), 16)
			value = index[m.group(3)]
			if lo == 0 and hi == MAX_CP - 1:
				default = value
			classes[lo:hi + 1] = [value] * (hi + 1 - lo)
	for line in data_lines(path):
		cps, value = (field.strip() for field in line.split(";"))
		lo, _, hi = cps.partition("..")
		lo = int(lo, 16)
		hi = int(hi, 16) if hi else lo
		classes[lo:hi + 1] = [index[value]] * (hi + 1 - lo)
	return classes, default


# The Joining_Type values in the order of PropertyValueAliases.txt: the
# short name of the data lines and the long name of the @missing lines.
JOINING_TYPES = (
	("C", "Join_Causing"), ("D", "Dual_Joining"), ("L", "Left_Joining"),
	("R", "Right_Joining"), ("T", "Transparent"), ("U", "Non_Joining"),
)
JOINING_INDEX = {name: i for i, names in enumerate(JOINING_TYPES)
	for name in names}

# The status values of IdnaMappingTable.txt. Unicode 16.0.0 removed the
# disallowed_STD3 values, so a file with them fails the parse.
IDNA_STATUSES = ("valid", "mapped", "deviation", "disallowed", "ignored")
IDNA_INDEX = {name: i for i, name in enumerate(IDNA_STATUSES)}
IDNA_MAX_MAPPING = 31


def parse_idna_mapping(path):
	"""Return the status index and the mapping of each code point."""
	status = [None] * MAX_CP
	mapping = [()] * MAX_CP
	for line in data_lines(path):
		fields = [field.strip() for field in line.split(";")]
		if fields[1] not in IDNA_INDEX:
			raise ValueError(f"{path}: unknown status '{fields[1]}'")
		target = tuple(int(c, 16) for c in fields[2].split()) \
			if len(fields) > 2 else ()
		lo, _, hi = fields[0].partition("..")
		lo = int(lo, 16)
		hi = int(hi, 16) if hi else lo
		status[lo:hi + 1] = [IDNA_INDEX[fields[1]]] * (hi + 1 - lo)
		mapping[lo:hi + 1] = [target] * (hi + 1 - lo)
	return status, mapping


def build_idna_entries(status, mapping):
	"""Return the entry index of each code point, the packed entries and
	the code points of all mappings. Equal mappings share their code
	points."""
	entry_of = {}
	entries = []
	data = []
	offset_of = {}
	indices = [0] * MAX_CP
	for cp in range(MAX_CP):
		key = (status[cp], mapping[cp])
		if key not in entry_of:
			seq = mapping[cp]
			if len(seq) > IDNA_MAX_MAPPING:
				raise ValueError(f"U+{cp:04X}: the mapping is too long")
			if seq not in offset_of:
				offset_of[seq] = len(data)
				data.extend(seq)
			entry_of[key] = len(entries)
			entries.append(status[cp] | len(seq) << 3 | offset_of[seq] << 8)
		indices[cp] = entry_of[key]
	if len(entries) > 0xFFFF:
		raise ValueError("the IDNA entries exceed a uint16_t index")
	if len(data) > 0xFFFFFF:
		raise ValueError("the IDNA mapping data exceeds a 24-bit offset")
	return indices, entries, data


# The bits of a word of the properties table. The low four bits hold the
# digit value.
UP_DIGIT_VALUE = 0xF
UP_DIGIT = 1 << 4
UP_DECIMAL = 1 << 5
UP_SPACE = 1 << 6
UP_PRINTABLE = 1 << 7
UP_CASED = 1 << 8
UP_CASE_IGNORABLE = 1 << 9
UP_LETTER = 1 << 10
UP_NUMERIC_VALUE = 1 << 11
UP_XID_START = 1 << 12
UP_XID_CONTINUE = 1 << 13
UP_MARK = 1 << 14

LETTER_CATEGORIES = frozenset(("Lu", "Ll", "Lt", "Lm", "Lo"))
MARK_CATEGORIES = frozenset(("Mn", "Mc", "Me"))

SPACE_BIDI_CLASSES = frozenset(("WS", "B", "S"))
NOT_PRINTABLE_CATEGORIES = frozenset(
	("Cc", "Cf", "Cs", "Co", "Cn", "Zl", "Zp", "Zs"))


def compute_unicode_properties(fields_of, proplist, derived, numeric_type):
	"""Return the property word of each code point. @p numeric_type maps
	Decimal, Digit and Numeric to their code points."""
	numeric = set().union(*numeric_type.values())
	space = proplist["White_Space"]
	cased = derived["Cased"]
	case_ignorable = derived["Case_Ignorable"]
	xid_start = derived["XID_Start"]
	xid_continue = derived["XID_Continue"]
	words = [0] * MAX_CP
	for cp in range(MAX_CP):
		fields = fields_of.get(cp)
		cat = fields[2] if fields else "Cn"
		bidi = fields[4] if fields else ""
		decimal = fields[6] if fields else ""
		digit = fields[7] if fields else ""
		word = 0
		# Numeric_Type=Decimal has field 6, Numeric_Type=Digit field 7 only.
		if digit:
			word |= UP_DIGIT | int(digit)
		if decimal:
			word |= UP_DECIMAL
		if cp in space or bidi in SPACE_BIDI_CLASSES:
			word |= UP_SPACE
		if cp == 0x20 or cat not in NOT_PRINTABLE_CATEGORIES:
			word |= UP_PRINTABLE
		if cp in cased:
			word |= UP_CASED
		if cp in case_ignorable:
			word |= UP_CASE_IGNORABLE
		if cat in LETTER_CATEGORIES:
			word |= UP_LETTER
		if cp in numeric:
			word |= UP_NUMERIC_VALUE
		if cp in xid_start:
			word |= UP_XID_START
		if cp in xid_continue:
			word |= UP_XID_CONTINUE
		if cat in MARK_CATEGORIES:
			word |= UP_MARK
		words[cp] = word
	return words


# The fields of UnicodeData.txt that hold the simple case mappings.
SIMPLE_UPPER_FIELD = 12
SIMPLE_LOWER_FIELD = 13


def compute_case(fields_of, special, field):
	"""Return the simple pairs of the UnicodeData.txt field @p field and
	the full mappings of @p special that differ from the simple one, each
	sorted by code point."""
	simple = []
	for cp in sorted(fields_of):
		if fields_of[cp][field]:
			simple.append((cp, int(fields_of[cp][field], 16)))
	simple_of = dict(simple)
	full = []
	for cp in sorted(special):
		mapping = special[cp]
		if mapping != (simple_of.get(cp, cp),):
			full.append((cp, mapping))
	return simple, full


def is_punct(cp, cat):
	# <cctype> ispunct also takes the ASCII symbols $+<=>^`|~ (category S*).
	return cat[0] == "P" or (cp < 0x80 and cat[0] == "S")


def compute_props(gc, derived, proplist):
	alpha = derived["Alphabetic"]
	upper = derived["Uppercase"]
	lower = derived["Lowercase"]
	space = proplist["White_Space"]
	props = [0] * MAX_CP
	for cp in range(MAX_CP):
		cat = gc.get(cp, "Cn")
		mask = 0
		if cp in alpha:
			mask |= UC_ALPHA
		if cp in upper:
			mask |= UC_UPPER
		if cp in lower:
			mask |= UC_LOWER
		if cat == "Nd":
			mask |= UC_DIGIT
		if mask & UC_DIGIT or cp in XDIGIT_EXTRA:
			mask |= UC_XDIGIT
		if mask & (UC_ALPHA | UC_DIGIT):
			mask |= UC_ALNUM
		if cp in space:
			mask |= UC_SPACE
		if cp == 0x0009 or cat == "Zs":
			mask |= UC_BLANK
		if cat == "Cc":
			mask |= UC_CNTRL
		if is_punct(cp, cat):
			mask |= UC_PUNCT
		if (not mask & (UC_CNTRL | UC_SPACE) and cp != 0
				and cat not in NO_GLYPH_CATEGORIES):
			mask |= UC_GRAPH
		# Zs and not isblank, so TAB stays unprintable as in <cctype>.
		if mask & UC_GRAPH or cat == "Zs":
			mask |= UC_PRINT
		props[cp] = mask
	return props


def build_two_stage(props):
	"""Deduplicate blocks in the order of their first use."""
	blocks = {}
	stage1 = []
	stage2 = []
	for start in range(0, len(props), BLOCK_SIZE):
		block = tuple(props[start:start + BLOCK_SIZE])
		if block not in blocks:
			blocks[block] = len(blocks)
			stage2.extend(block)
		stage1.append(blocks[block])
	return stage1, stage2, len(blocks)


def emit_array(out, values):
	rows = []
	for i in range(0, len(values), 8):
		rows.append("    " + ", ".join(
			f"0x{v:04X}" for v in values[i:i + 8]))
	out.append(",\n".join(rows))


HEADER_TOP = """\
// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// ============================================================================
// Unicode character class lookup tables for char32_t.
// Unicode version: {version}
// ============================================================================

#ifndef __IDNI__PARSER__UTILITY__CHARCLASSES_UNICODE_GENERATED_H__
#define __IDNI__PARSER__UTILITY__CHARCLASSES_UNICODE_GENERATED_H__

#include <cstdint>

namespace idni::charclasses {{

inline constexpr const char* unicode_version = "{version}";

// Property bitmask bits — one bit per <cctype> class
enum unicode_prop : uint16_t {{
    UC_ALPHA  = 1 << 0,   // isalpha  (DerivedCoreProperties: Alphabetic)
    UC_UPPER  = 1 << 1,   // isupper  (DerivedCoreProperties: Uppercase)
    UC_LOWER  = 1 << 2,   // islower  (DerivedCoreProperties: Lowercase)
    UC_DIGIT  = 1 << 3,   // isdigit  (General_Category = Nd)
    UC_XDIGIT = 1 << 4,   // isxdigit (Nd | hex letters A-F/a-f, plus fullwidth)
    UC_ALNUM  = 1 << 5,   // isalnum  (UC_ALPHA | UC_DIGIT)
    UC_SPACE  = 1 << 6,   // isspace  (PropList: White_Space)
    UC_BLANK  = 1 << 7,   // isblank  (U+0009 | General_Category = Zs)
    UC_CNTRL  = 1 << 8,   // iscntrl  (General_Category = Cc)
    UC_PUNCT  = 1 << 9,   // ispunct  (General_Category P*, plus ASCII S* as in <cctype>)
    UC_GRAPH  = 1 << 10,  // isgraph  (visible glyph, not control/space/unassigned)
    UC_PRINT  = 1 << 11,  // isprint  (isgraph | General_Category = Zs)
}};

// Stage 1: maps high 13 bits (cp >> 8) to a block index.
// {stage1_len} entries, {blocks} unique blocks.
inline constexpr uint16_t stage1[{stage1_len}] = {{
"""


def render_header(version, stage1, stage2, blocks):
	out = [HEADER_TOP.format(version=version, stage1_len=len(stage1),
		blocks=blocks)]
	emit_array(out, stage1)
	out.append(f"\n}};\n\ninline constexpr uint16_t stage2[{len(stage2)}] = {{\n")
	emit_array(out, stage2)
	out.append("\n};\n\n} // namespace idni::charclasses\n\n"
		"#endif //__IDNI__PARSER__UTILITY__CHARCLASSES_UNICODE_GENERATED_H__\n")
	return "".join(out)


PROPERTIES_TOP = """\
// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// ============================================================================
// Unicode property lookup tables for char32_t.
// Unicode version: {version}
// ============================================================================

#ifndef __IDNI__PARSER__UTILITY__UNICODE_PROPERTIES_GENERATED_H__
#define __IDNI__PARSER__UTILITY__UNICODE_PROPERTIES_GENERATED_H__

#include <cstdint>

namespace idni::charclasses::unicode::tables {{

inline constexpr const char* unicode_version = "{version}";

// The bits of a word of props_stage2. The low four bits hold the digit value.
enum property_bit : uint16_t {{
    UP_DIGIT_VALUE = 0xF,     // the value of a UP_DIGIT code point
    UP_DIGIT       = 1 << 4,  // Numeric_Type = Decimal or Digit
    UP_DECIMAL     = 1 << 5,  // Numeric_Type = Decimal
    UP_SPACE       = 1 << 6,  // White_Space, or Bidi_Class WS, B or S
    UP_PRINTABLE   = 1 << 7,  // U+0020, or no category Cc Cf Cs Co Cn Zl Zp Zs
    UP_CASED       = 1 << 8,  // DerivedCoreProperties: Cased
    UP_CASE_IGNORABLE = 1 << 9,  // DerivedCoreProperties: Case_Ignorable
    UP_LETTER      = 1 << 10, // General_Category Lu, Ll, Lt, Lm or Lo
    UP_NUMERIC_VALUE = 1 << 11, // Numeric_Type = Decimal, Digit or Numeric
    UP_XID_START   = 1 << 12, // DerivedCoreProperties: XID_Start
    UP_XID_CONTINUE = 1 << 13, // DerivedCoreProperties: XID_Continue
    UP_MARK        = 1 << 14, // General_Category Mn, Mc or Me
}};

// Stage 1: maps the high bits (cp >> 8) to a block index.
// {stage1_len} entries, {blocks} unique blocks.
inline constexpr uint16_t props_stage1[{stage1_len}] = {{
"""


BIDI_TOP = """\
// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Unicode Bidi_Class lookup tables for char32_t.
// Unicode version: {version}

#ifndef __IDNI__PARSER__UTILITY__BIDI_CLASS_GENERATED_H__
#define __IDNI__PARSER__UTILITY__BIDI_CLASS_GENERATED_H__

#include <cstdint>

namespace idni::charclasses::unicode::tables {{

inline constexpr const char* bidi_unicode_version = "{version}";

// A value of bidi_stage2 is the index of a Bidi_Class in the order of
// UAX #9 table 4:
// {names}.
inline constexpr uint8_t bidi_class_count = {count};

// The class of a code point without a data line and outside each block
// that has its own @missing line.
inline constexpr uint8_t bidi_default = {default};

// Stage 1: maps the high bits (cp >> 8) to a block index.
// {stage1_len} entries, {blocks} unique blocks.
inline constexpr uint16_t bidi_stage1[{stage1_len}] = {{
"""


def render_bidi_header(version, stage1, stage2, blocks, default):
	out = [BIDI_TOP.format(version=version, stage1_len=len(stage1),
		blocks=blocks, default=default, count=len(BIDI_CLASSES),
		names=", ".join(short for short, _ in BIDI_CLASSES))]
	emit_array(out, stage1)
	out.append(f"\n}};\n\ninline constexpr uint8_t bidi_stage2[{len(stage2)}] = {{\n")
	rows = []
	for i in range(0, len(stage2), 16):
		rows.append("    " + ", ".join(f"{v:2d}" for v in stage2[i:i + 16]))
	out.append(",\n".join(rows))
	out.append("\n};\n\n} // namespace idni::charclasses::unicode::tables\n\n"
		"#endif //__IDNI__PARSER__UTILITY__BIDI_CLASS_GENERATED_H__\n")
	return "".join(out)


JOINING_TOP = """\
// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Unicode Joining_Type lookup tables for char32_t. Unicode version: {version}

#ifndef __IDNI__PARSER__UTILITY__JOINING_TYPE_GENERATED_H__
#define __IDNI__PARSER__UTILITY__JOINING_TYPE_GENERATED_H__

#include <cstdint>

namespace idni::charclasses::unicode::tables {{

inline constexpr const char* joining_unicode_version = "{version}";

// A value of joining_stage2 is the index of a Joining_Type in the order of
// PropertyValueAliases.txt:
// {names}.
inline constexpr uint8_t joining_type_count = {count};

// The type of a code point without a data line.
inline constexpr uint8_t joining_default = {default};

// Stage 1: maps the high bits (cp >> 8) to a block index.
// {stage1_len} entries, {blocks} unique blocks.
inline constexpr uint16_t joining_stage1[{stage1_len}] = {{
"""


def render_joining_header(version, stage1, stage2, blocks, default):
	out = [JOINING_TOP.format(version=version, stage1_len=len(stage1),
		blocks=blocks, default=default, count=len(JOINING_TYPES),
		names=", ".join(short for short, _ in JOINING_TYPES))]
	emit_array(out, stage1)
	out.append(f"\n}};\n\ninline constexpr uint8_t joining_stage2[{len(stage2)}] = {{\n")
	emit_decimal(out, stage2, 16)
	out.append("\n};\n\n} // namespace idni::charclasses::unicode::tables\n\n"
		"#endif //__IDNI__PARSER__UTILITY__JOINING_TYPE_GENERATED_H__\n")
	return "".join(out)


IDNA_TOP = """\
// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// UTS #46 IDNA mapping lookup tables for char32_t (IdnaMappingTable.txt).
// Unicode version: {version}

#ifndef __IDNI__PARSER__UTILITY__IDNA_MAPPING_GENERATED_H__
#define __IDNI__PARSER__UTILITY__IDNA_MAPPING_GENERATED_H__

#include <cstdint>

namespace idni::charclasses::unicode::tables {{

inline constexpr const char* idna_unicode_version = "{version}";

// The status bits of an entry hold an index in this order:
// {names}.
inline constexpr uint8_t idna_status_count = {count};

// Stage 1: maps the high bits (cp >> 8) to a block index.
// {stage1_len} entries, {blocks} unique blocks.
inline constexpr uint16_t idna_stage1[{stage1_len}] = {{
"""


def render_idna_header(version, stage1, stage2, blocks, entries, data):
	out = [IDNA_TOP.format(version=version, stage1_len=len(stage1),
		blocks=blocks, count=len(IDNA_STATUSES),
		names=", ".join(IDNA_STATUSES))]
	emit_array(out, stage1)
	out.append(f"\n}};\n\n// Stage 2: the index of the entry of each code point.\n"
		f"inline constexpr uint16_t idna_stage2[{len(stage2)}] = {{\n")
	emit_array(out, stage2)
	out.append(f"\n}};\n\n// An entry: the status in bits 0 to 2, the length of "
		"the mapping in bits\n// 3 to 7, and its offset in idna_mapping_data from "
		"bit 8.\n"
		f"inline constexpr uint32_t idna_entries[{len(entries)}] = {{\n")
	emit_hex32(out, entries, 8)
	out.append(f"\n}};\n\n// The code points of all mappings.\n"
		f"inline constexpr char32_t idna_mapping_data[{len(data)}] = {{\n")
	emit_hex32(out, data, 8)
	out.append("\n};\n\n} // namespace idni::charclasses::unicode::tables\n\n"
		"#endif //__IDNI__PARSER__UTILITY__IDNA_MAPPING_GENERATED_H__\n")
	return "".join(out)


# (code point, the short name of its Joining_Type) in both versions.
JOINING_CHECKS = (
	(0x200D, "C"), (0x0640, "C"), (0x0628, "D"), (0xA872, "L"),
	(0x0627, "R"), (0x0300, "T"), (0x00AD, "T"), (0x0041, "U"),
	(0x200C, "U"), (0x0000, "U"), (0x10FFFF, "U"),
)


def joining_selftest(types, default, stage1, stage2, fields_of):
	errors = []
	if default != JOINING_INDEX["U"]:
		errors.append("the default of 0000..10FFFF is not Non_Joining")
	if None in types:
		errors.append(f"U+{types.index(None):04X} has no Joining_Type")
	for cp in range(MAX_CP):
		got = stage2[stage1[cp >> 8] * BLOCK_SIZE + (cp & (BLOCK_SIZE - 1))]
		if got != types[cp]:
			errors.append(f"U+{cp:04X}: table {got}, computed {types[cp]}")
	# Joining_Type is Transparent for each Mn and Me code point.
	for cp, f in fields_of.items():
		if f[2] in ("Mn", "Me") and types[cp] != JOINING_INDEX["T"]:
			errors.append(f"U+{cp:04X}: a mark is not Transparent")
	for cp, name in JOINING_CHECKS:
		if types[cp] != JOINING_INDEX[name]:
			errors.append(f"U+{cp:04X}: Joining_Type is not {name}")
	if set(types) != set(range(len(JOINING_TYPES))):
		errors.append("a Joining_Type has no code point")
	report_errors(errors)
	return not errors


# (code point, status, mapping) in both versions: each status, a long
# mapping, and the ends of the code space.
IDNA_CHECKS = (
	(0x0061, "valid", ()), (0x002D, "valid", ()), (0x0000, "valid", ()),
	(0x0041, "mapped", (0x0061,)), (0x00AA, "mapped", (0x0061,)),
	(0x2163, "mapped", (0x0069, 0x0076)),
	(0xFDFA, "mapped", (0x0635, 0x0644, 0x0649, 0x0020, 0x0627, 0x0644,
		0x0644, 0x0647, 0x0020, 0x0639, 0x0644, 0x064A, 0x0647, 0x0020,
		0x0648, 0x0633, 0x0644, 0x0645)),
	(0x00DF, "deviation", (0x0073, 0x0073)), (0x03C2, "deviation", (0x03C3,)),
	(0x200C, "deviation", ()), (0x200D, "deviation", ()),
	(0x00AD, "ignored", ()), (0x200B, "ignored", ()),
	(0xD800, "disallowed", ()), (0xFFFF, "disallowed", ()),
	(0x10FFFF, "disallowed", ()),
)


def idna_selftest(status, mapping, stage1, stage2, entries, data):
	errors = []
	if None in status:
		errors.append(f"U+{status.index(None):04X} has no IDNA status")
	for cp in range(MAX_CP):
		entry = entries[stage2[stage1[cp >> 8] * BLOCK_SIZE
			+ (cp & (BLOCK_SIZE - 1))]]
		offset, length = entry >> 8, entry >> 3 & 0x1F
		if entry & 7 != status[cp] or tuple(
				data[offset:offset + length]) != mapping[cp]:
			errors.append(f"U+{cp:04X}: the table differs from the file")
	for cp in range(MAX_CP):
		mapped = IDNA_STATUSES[status[cp]] == "mapped"
		if mapped != bool(mapping[cp]) and status[cp] != IDNA_INDEX["deviation"]:
			errors.append(f"U+{cp:04X}: the mapping does not fit the status")
	for cp, name, target in IDNA_CHECKS:
		if status[cp] != IDNA_INDEX[name] or mapping[cp] != target:
			errors.append(f"U+{cp:04X}: not {name} with its mapping")
	if set(status) != set(range(len(IDNA_STATUSES))):
		errors.append("an IDNA status has no code point")
	report_errors(errors)
	return not errors


# (code point, the short name of its Bidi_Class) in both versions: one of
# each class, and the @missing defaults of unassigned code points.
BIDI_CHECKS = (
	(0x0041, "L"), (0x05D0, "R"), (0x0627, "AL"), (0x0030, "EN"),
	(0x002B, "ES"), (0x0023, "ET"), (0x0660, "AN"), (0x002C, "CS"),
	(0x0300, "NSM"), (0x00AD, "BN"), (0x000A, "B"), (0x0009, "S"),
	(0x0020, "WS"), (0x0021, "ON"), (0x202A, "LRE"), (0x202D, "LRO"),
	(0x202B, "RLE"), (0x202E, "RLO"), (0x202C, "PDF"), (0x2066, "LRI"),
	(0x2067, "RLI"), (0x2068, "FSI"), (0x2069, "PDI"), (0x0000, "BN"),
	(0x05FF, "R"), (0x07BF, "AL"), (0x20CF, "ET"), (0x1EFFF, "R"),
	(0xFDD0, "BN"), (0x10FFFF, "BN"), (0x30000, "L"),
)


def bidi_selftest(classes, default, stage1, stage2, fields_of):
	errors = []
	if default != BIDI_INDEX["L"]:
		errors.append("the default of 0000..10FFFF is not Left_To_Right")
	if None in classes:
		errors.append(f"U+{classes.index(None):04X} has no Bidi_Class")
	for cp in range(MAX_CP):
		got = stage2[stage1[cp >> 8] * BLOCK_SIZE + (cp & (BLOCK_SIZE - 1))]
		if got != classes[cp]:
			errors.append(f"U+{cp:04X}: table {got}, computed {classes[cp]}")
	# UnicodeData.txt field 4 is the Bidi_Class of an assigned code point.
	for cp, f in fields_of.items():
		if BIDI_INDEX[f[4]] != classes[cp]:
			errors.append(f"U+{cp:04X}: Bidi_Class {f[4]} in UnicodeData.txt")
	for cp, name in BIDI_CHECKS:
		if classes[cp] != BIDI_INDEX[name]:
			errors.append(f"U+{cp:04X}: Bidi_Class is not {name}")
	if set(classes) != set(range(len(BIDI_CLASSES))):
		errors.append("a Bidi_Class has no code point")
	report_errors(errors)
	return not errors


def emit_hex32(out, values, per_row):
	rows = []
	for i in range(0, len(values), per_row):
		rows.append("    " + ", ".join(
			f"0x{v:06X}" for v in values[i:i + per_row]))
	out.append(",\n".join(rows))


def emit_case_tables(out, case, simple, full):
	out.append(f"\n}};\n\n// The simple {case}case mapping: pairs of a code point "
		f"and its {case}case,\n// sorted by code point. A code point that is not "
		"here maps to itself.\n"
		f"inline constexpr uint32_t {case}_simple[{2 * len(simple)}] = {{\n")
	emit_hex32(out, [v for pair in simple for v in pair], 8)
	flat = []
	for cp, mapping in full:
		flat.extend((cp, len(mapping)) + mapping + (0,) * (3 - len(mapping)))
	out.append(f"\n}};\n\n// The unconditional full {case}case mapping that "
		"differs from the simple one:\n// a code point, the length of its "
		"mapping and three code points, sorted\n// by code point.\n"
		f"inline constexpr uint32_t {case}_full[{len(flat)}] = {{\n")
	emit_hex32(out, flat, 5)


def render_properties_header(version, stage1, stage2, blocks, lower, upper):
	out = [PROPERTIES_TOP.format(version=version, stage1_len=len(stage1),
		blocks=blocks)]
	emit_array(out, stage1)
	out.append(f"\n}};\n\ninline constexpr uint16_t props_stage2[{len(stage2)}] = {{\n")
	emit_array(out, stage2)
	emit_case_tables(out, "lower", *lower)
	emit_case_tables(out, "upper", *upper)
	out.append("\n};\n\n} // namespace idni::charclasses::unicode::tables\n\n"
		"#endif //__IDNI__PARSER__UTILITY__UNICODE_PROPERTIES_GENERATED_H__\n")
	return "".join(out)


# (code point, the digit value or None, the bits that must be set, the bits
# that must be clear)
PROPERTY_CHECKS = (
	(0x0031, 1, UP_DIGIT | UP_DECIMAL | UP_PRINTABLE, UP_SPACE),
	(0xFF11, 1, UP_DIGIT | UP_DECIMAL | UP_PRINTABLE, UP_SPACE),
	(0x0661, 1, UP_DIGIT | UP_DECIMAL | UP_PRINTABLE, UP_SPACE),
	(0x00B2, 2, UP_DIGIT | UP_PRINTABLE, UP_DECIMAL),
	(0x2028, None, UP_SPACE, UP_DIGIT | UP_PRINTABLE),
	(0x00A0, None, UP_SPACE, UP_DIGIT | UP_PRINTABLE),
	(0x0020, None, UP_SPACE | UP_PRINTABLE, UP_DIGIT),
	(0x001C, None, UP_SPACE, UP_PRINTABLE),
	(0x0007, None, 0, UP_SPACE | UP_PRINTABLE | UP_DIGIT),
	(0x00AD, None, 0, UP_PRINTABLE),
	(0xD800, None, 0, 0xFF),
	(0x10FFFF, None, 0, 0xFF),
)


# (code point, bits that must be set, bits that must be clear)
SPOT_CHECKS = (
	(0x00C0, UC_ALPHA | UC_UPPER, UC_LOWER),
	(0x0660, UC_DIGIT | UC_XDIGIT | UC_ALNUM, UC_ALPHA),
	(0x3000, UC_SPACE | UC_BLANK | UC_PRINT, UC_GRAPH),
	(0x4E00, UC_ALPHA | UC_GRAPH | UC_PRINT, UC_DIGIT),
	(0x1F600, UC_GRAPH | UC_PRINT, UC_ALPHA),
	(0x200B, 0, UC_SPACE | UC_GRAPH | UC_PRINT),
	(0x00A0, UC_SPACE | UC_BLANK, UC_ALPHA | UC_GRAPH),
	(0x00AD, 0, UC_ALPHA | UC_GRAPH),
	(0x00A9, UC_GRAPH | UC_PRINT, UC_ALPHA | UC_PUNCT),
	(0xFF21, UC_ALPHA | UC_XDIGIT, UC_DIGIT),
	(0xD800, 0, 0xFFFF),
	(0x10FFFF, 0, 0xFFFF),
)

# Python's str methods differ from <cctype> on ASCII in a few places, so
# the C locale classes are written out here.
ASCII_CLASSES = (
	(UC_ALPHA, lambda c: chr(c).isascii() and chr(c).isalpha()),
	(UC_UPPER, lambda c: 0x41 <= c <= 0x5A),
	(UC_LOWER, lambda c: 0x61 <= c <= 0x7A),
	(UC_DIGIT, lambda c: 0x30 <= c <= 0x39),
	(UC_XDIGIT, lambda c: chr(c) in "0123456789abcdefABCDEF"),
	(UC_ALNUM, lambda c: chr(c).isascii() and chr(c).isalnum()),
	(UC_SPACE, lambda c: chr(c) in " \t\n\v\f\r"),
	(UC_BLANK, lambda c: chr(c) in " \t"),
	(UC_CNTRL, lambda c: c < 0x20 or c == 0x7F),
	(UC_PUNCT, lambda c: 0x21 <= c <= 0x7E and not chr(c).isalnum()),
	(UC_GRAPH, lambda c: 0x21 <= c <= 0x7E),
	(UC_PRINT, lambda c: 0x20 <= c <= 0x7E),
)


def selftest(props, stage1, stage2, gc, derived, proplist):
	errors = []

	def lookup(cp):
		return stage2[stage1[cp >> 8] * BLOCK_SIZE + (cp & (BLOCK_SIZE - 1))]

	for cp in range(MAX_CP):
		if lookup(cp) != props[cp]:
			errors.append(f"U+{cp:04X}: table 0x{lookup(cp):04X}, "
				f"computed 0x{props[cp]:04X}")
	for cp in range(0x80):
		for bit, expected in ASCII_CLASSES:
			if bool(props[cp] & bit) != expected(cp):
				errors.append(f"U+{cp:04X}: bit 0x{bit:04X} differs from <cctype>")
	for cp, must_set, must_clear in SPOT_CHECKS:
		mask = props[cp]
		if mask & must_set != must_set or mask & must_clear:
			errors.append(f"U+{cp:04X}: 0x{mask:04X} fails the spot check")
	# Each bit against its own data source.
	sources = (
		(UC_ALPHA, derived["Alphabetic"]),
		(UC_UPPER, derived["Uppercase"]),
		(UC_LOWER, derived["Lowercase"]),
		(UC_SPACE, proplist["White_Space"]),
		(UC_DIGIT, {c for c, v in gc.items() if v == "Nd"}),
		(UC_CNTRL, {c for c, v in gc.items() if v == "Cc"}),
		(UC_PUNCT, {c for c, v in gc.items() if is_punct(c, v)}),
	)
	for bit, cps in sources:
		table = {cp for cp in range(MAX_CP) if props[cp] & bit}
		if table != cps:
			errors.append(f"bit 0x{bit:04X}: {len(table ^ cps)} code points "
				"differ from the data files")
	report_errors(errors)
	return not errors


def properties_selftest(words, stage1, stage2, fields_of, proplist, derived,
		numeric_type, lower, upper, special_lower, special_upper):
	simple, full = lower
	errors = []
	for cp in range(MAX_CP):
		got = stage2[stage1[cp >> 8] * BLOCK_SIZE + (cp & (BLOCK_SIZE - 1))]
		if got != words[cp]:
			errors.append(f"U+{cp:04X}: table 0x{got:04X}, "
				f"computed 0x{words[cp]:04X}")
	for cp, value, must_set, must_clear in PROPERTY_CHECKS:
		word = words[cp]
		if word & must_set != must_set or word & must_clear or (value
				is not None and word & UP_DIGIT_VALUE != value):
			errors.append(f"U+{cp:04X}: 0x{word:04X} fails the spot check")
	space = {cp for cp, f in fields_of.items() if f[4] in SPACE_BIDI_CLASSES}
	space |= proplist["White_Space"]
	if {cp for cp in range(MAX_CP) if words[cp] & UP_SPACE} != space:
		errors.append("UP_SPACE differs from the data files")
	marks = {cp for cp, f in fields_of.items() if f[2] in MARK_CATEGORIES}
	if {cp for cp in range(MAX_CP) if words[cp] & UP_MARK} != marks:
		errors.append("UP_MARK differs from the data files")
	for cp, mark in ((0x0300, True), (0x0903, True), (0x20DD, True),
			(0x0041, False), (0x200C, False)):
		if bool(words[cp] & UP_MARK) != mark:
			errors.append(f"U+{cp:04X}: 0x{words[cp]:04X} fails the mark check")
	letters = {cp for cp, f in fields_of.items() if f[2] in LETTER_CATEGORIES}
	if {cp for cp in range(MAX_CP) if words[cp] & UP_LETTER} != letters:
		errors.append("UP_LETTER differs from the data files")
	numeric = set().union(*numeric_type.values())
	if {cp for cp in range(MAX_CP) if words[cp] & UP_NUMERIC_VALUE} != numeric:
		errors.append("UP_NUMERIC_VALUE differs from the data files")
	# Numeric_Type Decimal and Digit are the code points with a digit value.
	digits = numeric_type["Decimal"] | numeric_type["Digit"]
	if {cp for cp in range(MAX_CP) if words[cp] & UP_DIGIT} != digits:
		errors.append("UP_DIGIT differs from DerivedNumericType.txt")
	for cp, bit in ((0x0903, 0), (0x2160, UP_LETTER), (0x00BD, UP_LETTER),
			(0x4E94, UP_DIGIT)):
		if words[cp] & bit:
			errors.append(f"U+{cp:04X}: 0x{words[cp]:04X} fails the spot check")
	for cp, bit in ((0x2160, UP_NUMERIC_VALUE), (0x00BD, UP_NUMERIC_VALUE),
			(0x4E94, UP_NUMERIC_VALUE | UP_LETTER), (0x0041, UP_LETTER),
			(0x02B0, UP_LETTER)):
		if words[cp] & bit != bit:
			errors.append(f"U+{cp:04X}: 0x{words[cp]:04X} fails the spot check")
	if words[0x0903] & (UP_LETTER | UP_NUMERIC_VALUE):
		errors.append("U+0903: a mark has the letter or the numeric bit")
	# U+037A has ID_Start, but its NFKC form has no XID_Start.
	for cp, must_set, must_clear in ((0x0041, UP_XID_START | UP_XID_CONTINUE,
			0), (0x005F, UP_XID_CONTINUE, UP_XID_START), (0x00B7,
			UP_XID_CONTINUE, UP_XID_START), (0x037A, 0, UP_XID_START
			| UP_XID_CONTINUE)):
		if words[cp] & must_set != must_set or words[cp] & must_clear:
			errors.append(f"U+{cp:04X}: 0x{words[cp]:04X} fails the XID check")
	for bit, name in ((UP_CASED, "Cased"), (UP_CASE_IGNORABLE,
			"Case_Ignorable"), (UP_XID_START, "XID_Start"),
			(UP_XID_CONTINUE, "XID_Continue")):
		if {cp for cp in range(MAX_CP) if words[cp] & bit} != derived[name]:
			errors.append(f"the {name} bit differs from the data files")
	for cp, f in fields_of.items():
		if bool(words[cp] & UP_DECIMAL) != bool(f[6]) or (f[6]
				and f[6] != f[7]):
			errors.append(f"U+{cp:04X}: the decimal value differs")
	if dict(simple).get(0x0130) != 0x0069 or dict(simple).get(0x0041) != 0x61:
		errors.append("the simple lowercase of U+0130 or U+0041 differs")
	if dict(full).get(0x0130) != (0x0069, 0x0307):
		errors.append("the full lowercase of U+0130 differs")
	if any(len(m) > 3 for m in list(special_lower.values())
			+ list(special_upper.values())):
		errors.append("a full mapping has more than three code points")
	upper_simple, upper_full = (dict(m) for m in upper)
	for cp, mapped in ((0x0061, 0x0041), (0x01C5, 0x01C4), (0x00E9, 0x00C9)):
		if upper_simple.get(cp) != mapped:
			errors.append(f"the simple uppercase of U+{cp:04X} differs")
	for cp in (0x0041, 0x00DF, 0x0031):
		if cp in upper_simple:
			errors.append(f"U+{cp:04X} has a simple uppercase")
	for cp, mapped in ((0x00DF, (0x0053, 0x0053)), (0xFB01, (0x0046, 0x0049)),
			(0x0149, (0x02BC, 0x004E)), (0x0390, (0x0399, 0x0308, 0x0301))):
		if upper_full.get(cp) != mapped:
			errors.append(f"the full uppercase of U+{cp:04X} differs")
	for cp, mapping in upper[1]:
		if mapping == (upper_simple.get(cp, cp),):
			errors.append(f"U+{cp:04X}: a full uppercase equals the simple one")
	report_errors(errors)
	return not errors


def report_errors(errors):
	for msg in errors[:50]:
		print(f"selftest: {msg}", file=sys.stderr)
	print(f"selftest: {'FAILED, ' + str(len(errors)) + ' errors' if errors else 'passed'}",
		file=sys.stderr)


def parse_canonical_decomp(s):
	if not s or s.startswith("<"):
		return None
	return tuple(int(x, 16) for x in s.split())


def hangul_decompose(syllable):
	sindex = syllable - SBase
	l = LBase + sindex // NCount
	v = VBase + (sindex % NCount) // TCount
	t = TBase + sindex % TCount
	if t == TBase:
		return (l, v)
	return (l, v, t)


def expanded_decomposition(fields_of, cp):
	if SBase <= cp < SBase + SCount:
		return hangul_decompose(cp)
	fields = fields_of.get(cp)
	if not fields:
		return (cp,)
	d = parse_canonical_decomp(fields[5])
	if not d:
		return (cp,)
	out = []
	for part in d:
		out.extend(expanded_decomposition(fields_of, part))
	return tuple(out)


def build_normalization_data(fields_of, ucd_dir):
	ccc = [0] * MAX_CP
	classes = parse_range_file(
		Path(ucd_dir) / "extracted" / "DerivedCombiningClass.txt")
	for value, points in classes.items():
		cc = int(value)
		for cp in points:
			ccc[cp] = cc
	excluded = parse_range_file(
		Path(ucd_dir) / "DerivedNormalizationProps.txt")["Full_Composition_Exclusion"]
	decomps = []
	for cp in range(MAX_CP):
		if SBase <= cp < SBase + SCount:
			continue
		expanded = expanded_decomposition(fields_of, cp)
		if expanded != (cp,):
			decomps.append((cp, expanded))
	compose = []
	for cp, fields in fields_of.items():
		d = parse_canonical_decomp(fields[5] if fields else "")
		if not d or len(d) != 2 or cp in excluded:
			continue
		compose.append((d[0], d[1], cp))
	compose.sort()
	return ccc, decomps, compose


def emit_decimal(out, values, per_row):
	rows = []
	for i in range(0, len(values), per_row):
		rows.append("    " + ", ".join(f"{v:3d}" for v in values[i:i + per_row]))
	out.append(",\n".join(rows))


def render_normalization_header(version, ccc, decomps, compose):
	c_stage1, c_stage2, _ = build_two_stage(ccc)
	indices = [0] * MAX_CP
	flat = []
	for index, (cp, seq) in enumerate(decomps, 1):
		if len(seq) > 4 or index > 0xFFFF:
			raise ValueError("canonical decomposition exceeds table limits")
		indices[cp] = index
		padded = list(seq) + [0] * (4 - len(seq))
		flat.extend((cp, len(seq), *padded))
	d_stage1, d_stage2, _ = build_two_stage(indices)
	compose_flat = []
	for a, b, r in compose:
		compose_flat.extend((a, b, r))
	top = f"""\
// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Unicode normalization tables (canonical combining class, decomposition,
// composition). Unicode version: {version}

#ifndef __IDNI__PARSER__UTILITY__NORMALIZATION_GENERATED_H__
#define __IDNI__PARSER__UTILITY__NORMALIZATION_GENERATED_H__

#include <cstdint>

namespace idni::charclasses::unicode::tables {{

inline constexpr const char* normalization_unicode_version = "{version}";

inline constexpr uint16_t ccc_stage1[{len(c_stage1)}] = {{
"""
	out = [top]
	emit_decimal(out, c_stage1, 16)
	out.append(f"\n}};\n\ninline constexpr uint8_t ccc_stage2[{len(c_stage2)}] = {{\n")
	emit_decimal(out, c_stage2, 16)
	out.append(f"\n}};\n\n// A zero index means no canonical decomposition.\n"
		f"inline constexpr uint16_t decomp_stage1[{len(d_stage1)}] = {{\n")
	emit_decimal(out, d_stage1, 16)
	out.append(f"\n}};\n\ninline constexpr uint16_t decomp_stage2[{len(d_stage2)}] = {{\n")
	emit_decimal(out, d_stage2, 16)
	out.append(f"\n}};\n\n// Expanded canonical decompositions: code point, "
		f"length, up to four code points.\n"
		f"inline constexpr uint32_t decomp_full[{len(flat)}] = {{\n")
	emit_hex32(out, flat, 6)
	out.append(f"\n}};\n\n// Composition triples: starter, combiner, "
		f"composite, sorted.\n"
		f"inline constexpr uint32_t compose_triples[{len(compose_flat)}] = {{\n")
	emit_hex32(out, compose_flat, 6)
	out.append("\n};\n\n} // namespace idni::charclasses::unicode::tables\n\n"
		"#endif // __IDNI__PARSER__UTILITY__NORMALIZATION_GENERATED_H__\n")
	return "".join(out)


def write_normalization_header(path, version, ccc, decomps, compose):
	text = render_normalization_header(version, ccc, decomps, compose)
	path = Path(path)
	path.parent.mkdir(parents=True, exist_ok=True)
	with open(path, "w", encoding="utf-8", newline="\n") as f:
		f.write(text)
	print(f"wrote {path}: {len(decomps)} decompositions, "
		f"{len(compose)} composition pairs", file=sys.stderr)


def ensure_unicode_license(dest):
	dest = Path(dest)
	if dest.is_file():
		return
	print(f"downloading {UNICODE_LICENSE_URL}", file=sys.stderr)
	with urllib.request.urlopen(UNICODE_LICENSE_URL) as response:
		dest.write_bytes(response.read())


def write_fixture(ucd_dir, version, root, name):
	"""Copy the data file @p name of the UCD folder into the fixture
	folder of its version."""
	fixture_dir = Path(root) / "tests" / "fixtures" / "unicode" / version
	fixture_dir.mkdir(parents=True, exist_ok=True)
	src = Path(ucd_dir) / name
	base = src.name
	if not src.is_file():
		raise FileNotFoundError(f"{src}: {base} is missing")
	dest = fixture_dir / base
	shutil.copyfile(src, dest)
	ensure_unicode_license(fixture_dir / "LICENSE-UNICODE.txt")
	print(f"wrote {dest} ({dest.stat().st_size} bytes)", file=sys.stderr)


def normalization_selftest(fields_of, ccc, decomps, compose):
	"""Spot-check tables against UCD-derived data."""
	decomp_of = {cp: seq for cp, seq in decomps}
	compose_map = {(a, b): r for a, b, r in compose}
	errors = []
	if ccc[0x0300] != 230:
		errors.append("U+0300 combining class is not 230")
	if (0x0041, 0x0308) not in compose_map:
		errors.append("compose U+0041 U+0308 is missing")
	exp = expanded_decomposition(fields_of, 0x00C7)
	got = decomp_of.get(0x00C7)
	if got != exp:
		errors.append("U+00C7 decomposition differs from UCD")
	for cp in (0x1100, 0x1161):
		if ccc[cp] != 0:
			errors.append(f"U+{cp:04X} Jamo combining class is not 0")
	for msg in errors[:20]:
		print(f"selftest: {msg}", file=sys.stderr)
	if errors:
		print(f"selftest: FAILED, {len(errors)} errors", file=sys.stderr)
		return False
	print("selftest: normalization passed", file=sys.stderr)
	return True


def main():
	parser = argparse.ArgumentParser(description=__doc__,
		formatter_class=argparse.RawDescriptionHelpFormatter)
	parser.add_argument("--unicode-version", default=UNICODE_VERSION,
		help=f"Unicode version to download (default {UNICODE_VERSION})")
	parser.add_argument("--ucd-dir",
		help="read the UCD files from this folder, do not download; "
		"IdnaMappingTable.txt is in its subfolder idna")
	parser.add_argument("--cache-dir", default=default_cache_dir(),
		help="folder for downloaded UCD files (default %(default)s)")
	parser.add_argument("--output",
		help="header of the classes to write (default "
		"src/utility/unicode/<version>/charclasses_unicode.generated.h)")
	parser.add_argument("--properties-output",
		help="header of the properties to write (default "
		"src/utility/unicode/<version>/unicode_properties.generated.h)")
	parser.add_argument("--bidi-output",
		help="header of the Bidi_Class to write (default "
		"src/utility/unicode/<version>/bidi_class.generated.h)")
	parser.add_argument("--normalization-output",
		help="header of the normalization tables to write (default "
		"src/utility/unicode/<version>/normalization.generated.h)")
	parser.add_argument("--idna-output",
		help="header of the IDNA mapping tables to write (default "
		"src/utility/unicode/<version>/idna_mapping.generated.h)")
	parser.add_argument("--joining-output",
		help="header of the Joining_Type to write (default "
		"src/utility/unicode/<version>/joining_type.generated.h)")
	parser.add_argument("--selftest", action="store_true",
		help="check the tables against the UCD files, do not write the header")
	args = parser.parse_args()
	(default_output, default_properties_output, default_bidi_output,
		default_normalization_output, default_idna_output,
		default_joining_output) = default_output_paths(args.unicode_version)
	if not args.output:
		args.output = default_output
	if not args.properties_output:
		args.properties_output = default_properties_output
	if not args.bidi_output:
		args.bidi_output = default_bidi_output
	if not args.normalization_output:
		args.normalization_output = default_normalization_output
	if not args.idna_output:
		args.idna_output = default_idna_output
	if not args.joining_output:
		args.joining_output = default_joining_output

	ucd_dir = args.ucd_dir or download_ucd(args.unicode_version, args.cache_dir)
	error = check_ucd_version(ucd_dir, args.unicode_version)
	if error:
		print(f"error: {error}", file=sys.stderr)
		return 1
	gc, derived, proplist = read_ucd(ucd_dir)
	props = compute_props(gc, derived, proplist)
	stage1, stage2, blocks = build_two_stage(props)
	fields_of = parse_unicode_fields(Path(ucd_dir) / "UnicodeData.txt")
	special_lower, special_upper = parse_special_casing(
		Path(ucd_dir) / "SpecialCasing.txt")
	numeric_type = parse_range_file(
		Path(ucd_dir) / "extracted" / "DerivedNumericType.txt")
	words = compute_unicode_properties(fields_of, proplist, derived,
		numeric_type)
	p_stage1, p_stage2, p_blocks = build_two_stage(words)
	lower = compute_case(fields_of, special_lower, SIMPLE_LOWER_FIELD)
	upper = compute_case(fields_of, special_upper, SIMPLE_UPPER_FIELD)
	bidi, bidi_default = parse_bidi_class(
		Path(ucd_dir) / "extracted" / "DerivedBidiClass.txt")
	b_stage1, b_stage2, b_blocks = build_two_stage(bidi)
	joining, joining_default = parse_enumerated(
		Path(ucd_dir) / "extracted" / "DerivedJoiningType.txt", JOINING_INDEX)
	j_stage1, j_stage2, j_blocks = build_two_stage(joining)
	idna_status, idna_map = parse_idna_mapping(Path(ucd_dir) / IDNA_FILE)
	idna_indices, idna_entries, idna_data = build_idna_entries(idna_status,
		idna_map)
	i_stage1, i_stage2, i_blocks = build_two_stage(idna_indices)

	norm = build_normalization_data(fields_of, ucd_dir)
	if args.selftest:
		ok = selftest(props, stage1, stage2, gc, derived, proplist)
		ok = properties_selftest(words, p_stage1, p_stage2, fields_of,
			proplist, derived, numeric_type, lower, upper, special_lower,
			special_upper) and ok
		ok = bidi_selftest(bidi, bidi_default, b_stage1, b_stage2,
			fields_of) and ok
		ok = normalization_selftest(fields_of, *norm) and ok
		ok = joining_selftest(joining, joining_default, j_stage1, j_stage2,
			fields_of) and ok
		ok = idna_selftest(idna_status, idna_map, i_stage1, i_stage2,
			idna_entries, idna_data) and ok
		return 0 if ok else 1

	text = render_header(args.unicode_version, stage1, stage2, blocks)
	Path(args.output).parent.mkdir(parents=True, exist_ok=True)
	with open(args.output, "w", encoding="utf-8", newline="\n") as f:
		f.write(text)
	print(f"wrote {args.output}: {blocks} unique blocks", file=sys.stderr)
	text = render_properties_header(args.unicode_version, p_stage1, p_stage2,
		p_blocks, lower, upper)
	Path(args.properties_output).parent.mkdir(parents=True, exist_ok=True)
	with open(args.properties_output, "w", encoding="utf-8",
			newline="\n") as f:
		f.write(text)
	print(f"wrote {args.properties_output}: {p_blocks} unique blocks, "
		f"{len(lower[0])} simple and {len(lower[1])} full lowercase mappings, "
		f"{len(upper[0])} simple and {len(upper[1])} full uppercase mappings",
		file=sys.stderr)
	text = render_bidi_header(args.unicode_version, b_stage1, b_stage2,
		b_blocks, bidi_default)
	Path(args.bidi_output).parent.mkdir(parents=True, exist_ok=True)
	with open(args.bidi_output, "w", encoding="utf-8", newline="\n") as f:
		f.write(text)
	print(f"wrote {args.bidi_output}: {b_blocks} unique blocks",
		file=sys.stderr)
	write_normalization_header(args.normalization_output,
		args.unicode_version, *norm)
	write_fixture(ucd_dir, args.unicode_version, ROOT, "NormalizationTest.txt")
	write_fixture(ucd_dir, args.unicode_version, ROOT, IDNA_TEST_FILE)
	text = render_joining_header(args.unicode_version, j_stage1, j_stage2,
		j_blocks, joining_default)
	Path(args.joining_output).parent.mkdir(parents=True, exist_ok=True)
	with open(args.joining_output, "w", encoding="utf-8", newline="\n") as f:
		f.write(text)
	print(f"wrote {args.joining_output}: {j_blocks} unique blocks",
		file=sys.stderr)
	text = render_idna_header(args.unicode_version, i_stage1, i_stage2,
		i_blocks, idna_entries, idna_data)
	Path(args.idna_output).parent.mkdir(parents=True, exist_ok=True)
	with open(args.idna_output, "w", encoding="utf-8", newline="\n") as f:
		f.write(text)
	print(f"wrote {args.idna_output}: {i_blocks} unique blocks, "
		f"{len(idna_entries)} entries, {len(idna_data)} mapped code points",
		file=sys.stderr)
	return 0


if __name__ == "__main__":
	sys.exit(main())
