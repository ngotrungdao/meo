#ifndef VO4_TYPE_STORAGE_H
#define VO4_TYPE_STORAGE_H

/* Included after Type. Keep V1 representation details out of policy checks. */
/* Embedded and weak lists share interned child shapes. The outer weak
   qualifier adds LIST_WEAK without changing the child's own qualifiers. */
enum { LIST_NONE, LIST_EMBED, LIST_WEAK = 1 << 20, LIST_VALUE_BASE = 2 * LIST_WEAK };

/* Only the collection encoding uses numeric ranges. RuntimeType is a
   separate identity and never participates in storage selection. */
static inline int map_or_set_tag(int tag) { return tag < LIST_NONE; }
static inline int list_tag(int tag) { return tag > LIST_NONE; }
static inline int value_list(int tag) { return tag >= LIST_VALUE_BASE; }
/* Weak references and values use stored slots rather than embedded children. */
static inline int stored_list(int tag) { return tag >= LIST_WEAK; }
static inline int weak_list(int tag) { return stored_list(tag) && !value_list(tag); }
static inline int nested_list(int tag) { return tag > LIST_EMBED && !value_list(tag) && tag != LIST_WEAK; }
int reference_list_type(Type member, int child);
int nested_list_child(int tag);
/* Value list tags must stay positive even when nullable types have negative IDs. */
int value_list_type(Type type);
static inline Type list_element_type(int list_type) {
    int encoded = list_type - LIST_VALUE_BASE;
    return encoded % 2 ? -(encoded / 2) : encoded / 2;
}
static inline int nullable_struct_tag(Type type) { return type <= -FIRST_STRUCT; }
static inline int nullable_scalar(Type type) {
    return (type >= NULL_INTEGER && type <= NULL_BOOL) || type == NULL_CHAR4;
}

#endif
