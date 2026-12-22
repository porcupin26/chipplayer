# Writes an assembler file that includes files as they are, with a list of their names and places:
# UADE's replayers, or the bundled tunes. TABLE is the list's name, FOLDERS and FILES are inside DIR.
# Plain CMake, so cross builds need no extra tool. The file goes through the C preprocessor, which picks the
# object format and the size of a pointer.
separate_arguments(files UNIX_COMMAND "${FILES}")
separate_arguments(folders UNIX_COMMAND "${FOLDERS}")
foreach(folder ${folders})
  file(GLOB_RECURSE inside RELATIVE "${DIR}" "${DIR}/${folder}/*")
  list(SORT inside)
  list(APPEND files ${inside})
endforeach()
set(data "")
set(table "")
set(i 0)
foreach(name ${files})
  string(APPEND data "Lname${i}: .asciz \"${name}\"\n.balign 4\nLbegin${i}: .incbin \"${DIR}/${name}\"\nLend${i}:\n")
  string(APPEND table "POINTER Lname${i}, Lbegin${i}, Lend${i}\n")
  math(EXPR i "${i} + 1")
endforeach()
file(WRITE "${OUT}" "#if defined(__LP64__) || defined(_WIN64)
#define POINTER .quad
#else
#define POINTER .long
#endif
#if defined(__APPLE__)
#define TABLE _${TABLE}
#else
#define TABLE ${TABLE}
#endif
#if defined(__ELF__)
.section .note.GNU-stack,\"\",%progbits
.hidden ${TABLE}
#endif
.data
.balign 8
.globl TABLE
TABLE:
${table}POINTER 0, 0, 0
${data}")
