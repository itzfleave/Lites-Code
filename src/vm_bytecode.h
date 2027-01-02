#pragma once
#include <cstdint>

// Stable bytecode shared by the Lites compiler and its portable VM.
enum LitesVmOp : uint8_t {
    LVM_HALT = 0,
    LVM_PUSH_IMM,
    LVM_PUSH_STRING,
    LVM_LOAD,
    LVM_STORE,
    LVM_CALL_BUILTIN,
    LVM_CALL_USER,
    LVM_RETURN,
    LVM_POP,
    LVM_NEG,
    LVM_NOT,
    LVM_ADD,
    LVM_SUB,
    LVM_MUL,
    LVM_DIV,
    LVM_MOD,
    LVM_COMPARE,
    LVM_JUMP,
    LVM_JUMP_IF_FALSE,
    LVM_LINE,
    LVM_SWAP,
    LVM_ROTATE3
};

enum LitesVmCompare : uint8_t {
    LVM_CMP_EQ = 0,
    LVM_CMP_NE,
    LVM_CMP_GT,
    LVM_CMP_LT,
    LVM_CMP_GE,
    LVM_CMP_LE
};
