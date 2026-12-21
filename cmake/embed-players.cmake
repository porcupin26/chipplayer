# Writes an assembler file that includes UADE's replayers as they are, with a list of their names and places.
# Plain CMake, so cross builds need no extra tool. The file goes through the C preprocessor, which picks the
# object format and the size of a pointer.
set(files eagleplayer.conf score)
file(GLOB_RECURSE players RELATIVE "${DIR}" "${DIR}/players/*")
list(SORT players)
list(APPEND files ${players})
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
#define TABLE _paulaFiles
#else
#define TABLE paulaFiles
#endif
#if defined(__ELF__)
.section .note.GNU-stack,\"\",%progbits
.hidden paulaFiles
#endif
.data
.balign 8
.globl TABLE
TABLE:
${table}POINTER 0, 0, 0
${data}")
