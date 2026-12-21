/* Stands in for the system's, for the same reason as prefix.h */
#undef assert
#define assert(condition) ((condition) ? (void) 0 : uade_embed_exit())
