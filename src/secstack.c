#include "secstack.h"
#include "canary_utils.h"
#include "dump_funcs.h"

#include <stdlib.h>
#include <assert.h>
#include <stdint.h>
#include <malloc.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include <stdalign.h>
#include <stdarg.h>


#define ASSERT_OK(stk) do { \
    StackStatus status = stack_verify((stk)); \
    \
    ON_DEBUG( \
    if (status != STACK_OK) { \
        dump_stack((stk), status); \
    } \
    \
    ) \
    assert(status == STACK_OK); \
} while (0)


const char *stack_error_str(StackStatus err) {
    switch (err) {
        case STACK_OK:
            return "stack ok";
        case STACK_INIT_ALLOC_ERROR:
            return "stack alloc error while initialization";
        case STACK_CANNOT_POP_FROM_EMPTY:
            return "cannot pop from empty stack";
        case STACK_SIZE_BIGGER_THAN_CAPACITY:
            return "stack size is bigger than its capacity";
        case STACK_CAPACITY_BIGGER_THAN_MUSABLE:
            return "stack capacity is bigger than size of memory allocated for it";
        case STACK_DATA_NULL_PTR:
            return "pointer to stack data is NULL";
        case STACK_LEFT_CANARY_SMASH_DETECTED:
            return "left canary smash detected";
        case STACK_RIGHT_CANARY_SMASH_DETECTED:
            return "right canary smash detected";
        case STACK_REALLOC_FAIL:
            return "stack realloc failed";
        case STACK_NULL:
            return "stack null pointer";
        case STACK_DATA_BAD_ALIGNMENT:
            return "stack data pointer is misaligned";
        case STACK_STRUCT_LEFT_CANARY_SMASH_DETECTED:
            return "struct left canary smash detected";
        case STACK_STRUCT_RIGHT_CANARY_SMASH_DETECTED:
            return "struct right canary smash detected";
        case STACK_INDEX_OUT_OF_RANGE:
            return "attempted to access stack by invalid index";
        default:
            return "unknown error";
    }
}


StackStatus stack_verify(stack_t *stk) {
    if (stk == NULL) {
        return STACK_NULL;
    }

    ON_DEBUG(
    if (!check_struct_l_canary(stk))
        return STACK_STRUCT_LEFT_CANARY_SMASH_DETECTED;

    if (!check_struct_r_canary(stk))
        return STACK_STRUCT_RIGHT_CANARY_SMASH_DETECTED;
    )

    if (stk->size > stk->capacity) {
        return STACK_SIZE_BIGGER_THAN_CAPACITY;
    }

    if (stk->data == NULL) {
        return STACK_DATA_NULL_PTR;
    }

    if ((size_t)(stk->data) % alignof(stk_elem_t) != 0) {
        return STACK_DATA_BAD_ALIGNMENT;
    }

    if (stk->capacity * sizeof(stk_elem_t) ON_DEBUG(+ CANARY_SIZE + left_cnry_size()) > malloc_usable_size(stk->data)) {
        return STACK_CAPACITY_BIGGER_THAN_MUSABLE;
    }

    ON_DEBUG(
    if (!check_l_canary(stk))
        return STACK_LEFT_CANARY_SMASH_DETECTED;
    
    if (!check_r_canary(stk))
        return STACK_RIGHT_CANARY_SMASH_DETECTED;
    )

    return STACK_OK;
}


StackStatus stack_init(stack_t *stk, size_t capacity
                       ON_DEBUG(,
                       const char *_dbug_var_name,
                       const char *_dbug_func_name,
                       const char *_dbug_filename,
                       const int _dbug_line)) {
    assert(stk != NULL);
    assert(capacity < (SIZE_MAX ON_DEBUG(- left_cnry_size() - CANARY_SIZE)) / sizeof(stk_elem_t));
    ON_DEBUG(
    assert(_dbug_var_name != NULL);
    assert(_dbug_func_name != NULL);
    assert(_dbug_filename != NULL);
    )

    size_t alloc_size = ON_DEBUG(left_cnry_size() + CANARY_SIZE * 2 +) capacity * sizeof(stk_elem_t);

    stk->data = calloc(alloc_size, 1);
    if ((stk->data) == NULL)
        return STACK_INIT_ALLOC_ERROR;

    stk->size = 0;
    stk->capacity = capacity;

    ON_DEBUG(
    stk->_dbug_var_name = _dbug_var_name;
    stk->_dbug_func_name = _dbug_func_name;
    stk->_dbug_filename = _dbug_filename;
    stk->_dbug_line = _dbug_line;
    
    set_struct_canaries(stk);
    set_canaries(stk);
    )

    ASSERT_OK(stk);

    return STACK_OK;
}


static void *recalloc(void *old_ptr, size_t new_size) {
    assert(old_ptr != NULL);

    void *tmp = realloc(old_ptr, new_size);
    if (tmp == NULL)
        return NULL;

    memset(tmp + new_size, 0, malloc_usable_size(tmp) - new_size);

    return tmp;
}


static StackStatus stack_resize(stack_t *stk, size_t new_capacity) {
    assert(stk != NULL);

    uint8_t *tmp = recalloc(stk->data,
                           ON_DEBUG(left_cnry_size() + CANARY_SIZE * 2 +) new_capacity * sizeof(stk_elem_t));

    if (tmp == NULL)
        return STACK_REALLOC_FAIL;

    stk->data = tmp;
    stk->capacity = new_capacity;

    return STACK_OK;
}


void stack_push(stack_t *stk, stk_elem_t elem, StackStatus *err) {
    assert(stk != NULL);
    ASSERT_OK(stk);

    if (stk->size == stk->capacity) {
        StackStatus status = stack_resize(stk, (1 > stk->capacity * 2) ? (1) : (stk->capacity * 2));
        if (status != STACK_OK) {
            if (err != NULL) *err = status;
            return;
        }
    }

    ON_DEBUG(
    move_right_canary(stk, true);
    )
    *(R_DATA + stk->size) = elem;
    stk->size++;

    if (err != NULL) *err = STACK_OK;

    ASSERT_OK(stk);
}

size_t stack_get_size(stack_t *stk) {
    assert(stk != NULL);

    return stk->size;
}

stk_elem_t *stack_get_elem_ptr(stack_t *stk, size_t ind, StackStatus *err) {
    assert(stk != NULL);

    if (ind >= stack_get_size(stk)) {
        if (err != NULL) *err = STACK_INDEX_OUT_OF_RANGE;
        return NULL;
    }

    return R_DATA + ind;
}

stk_elem_t stack_get_elem(stack_t *stk, size_t ind, StackStatus *err) {
    assert(stk != NULL);
    
    stk_elem_t *elem_ptr = stack_get_elem_ptr(stk, ind, err);
    if (elem_ptr != NULL) return *elem_ptr;

    return (stk_elem_t){};
}

stk_elem_t stack_pop(stack_t *stk, StackStatus *err) {
    assert(stk != NULL);
    ASSERT_OK(stk);

    if (stk->size == 0) {
        if (err != NULL) *err = STACK_CANNOT_POP_FROM_EMPTY;
        return (stk_elem_t){};
    }

    stk_elem_t last_elem = *(R_DATA + stk->size - 1);
    ON_DEBUG(
    move_right_canary(stk, false);
    )

    if (stk->size - 1 <= stk->capacity / 4) {
        StackStatus status = stack_resize(stk, stk->capacity / 2);
        if (status != STACK_OK) {
            if (err != NULL) *err = status;
            return (stk_elem_t){};
        }
    }

    stk->size--;

    ASSERT_OK(stk);

    if (err != NULL) *err = STACK_OK;

    return last_elem;
}

StackStatus stack_pop_n(stack_t *stk, size_t n, ...) {
    va_list args;
    va_start(args, n);

    while (n--) {
        StackStatus status = 0;

        stk_elem_t *out_var = va_arg(args, stk_elem_t *);
        if (out_var == NULL)
            continue;
        
        *out_var = stack_pop(stk, &status);

        if (status != STACK_OK) {
            va_end(args);
            return status;
        }
    }

    va_end(args);
    return STACK_OK;
}

void stack_destroy(stack_t *stk) {
    assert(stk != NULL);
    
    free(stk->data);
    stk->data = NULL;
}
