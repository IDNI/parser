# Writes the files of INPUTS, separated by |, one after the other, into
# OUTPUT. Run with cmake -P.
cmake_minimum_required(VERSION 3.20)
string(REPLACE "|" ";" INPUTS "${INPUTS}")
set(text "")
foreach(f IN LISTS INPUTS)
	file(READ "${f}" part)
	string(APPEND text "${part}")
endforeach()
file(WRITE "${OUTPUT}" "${text}")
