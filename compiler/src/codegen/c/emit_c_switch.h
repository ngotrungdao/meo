#ifndef VO4_EMIT_C_SWITCH_H
#define VO4_EMIT_C_SWITCH_H

#include "emit_c_lowering.h"

typedef struct SwitchSubject {
    Value value;
    const char *weak;
    const char *target;
    Class *class_type;
    int is_object;
} SwitchSubject;

typedef struct SwitchPlan {
    SwitchArm *arm;
    const char *condition;
    Class *class_type;
    StructType *struct_type;
} SwitchPlan;

int emit_c_has_default_pattern(SwitchArm *arms);
void emit_c_validate_switch_patterns(SwitchArm *arms, SwitchSubject subject,
                                     StructType *enumeration, StructType *structure,
                                     int expression_switch);
SwitchSubject emit_c_switch_subject(EmitCContext *ctx, Expression *expression);
SwitchPlan *emit_c_prepare_switch(EmitCContext *ctx, SwitchArm *arms, SwitchSubject subject,
                                  StructType *enumeration, StructType *structure);
void emit_c_switch_bindings(EmitCContext *ctx, SwitchPlan *plan, SwitchSubject subject);
Value emit_c_switch_expression(EmitCContext *ctx, Expression *expression, Type expected);

#endif
