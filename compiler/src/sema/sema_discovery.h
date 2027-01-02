#ifndef MEO_SEMA_DISCOVERY_H
#define MEO_SEMA_DISCOVERY_H

#include "sema_internal.h"

/* Private recursive walk. Keep discovery, effect collection and reporting
   on the same traversal, with each rule owned by its destination. */

/* sema_specialization.c */
void discover(Expression *e, Type expected, Class *weak);

/* sema_destinations.c */
void require_projection(Expression *e);
void check_weak_destination(Expression *value, Class *owner, int list_type);
void check_operand(Expression *input, Type expected);
void discover_binary(Expression *e, Type expected);
void discover_destination(Expression *e, Type expected, Class *weak, const char *role);
void discover_value(Expression *e, Type expected, Class *weak);

/* sema_arguments.c */
CallArgument *bind_effect_arguments(Expression *args, Function *target);
void require_meo_arguments(Expression *args);
void discover_arguments(Expression *args, Function *target, StructType *callable);
ReadyOp *discover_ready_factory(Statement *s);
int builtin_arguments(Expression *e);

/* sema_collection_calls.c */
void collection_reference(Expression *input, Class *leaf, int tag, const char *role);
void discover_index(Expression *e, Statement *assignment);
int discover_collection_call(Expression *e);

/* sema_replies.c */
void discover_reply(Expression *args, Function *target);
void verify_replies(void);

#endif
