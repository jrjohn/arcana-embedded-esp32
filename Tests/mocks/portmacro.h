#pragma once
#include <stdint.h>

/* Port-level types — must come before FreeRTOS.h redefines */
typedef uint32_t      StackType_t;
typedef long          BaseType_t;
typedef unsigned long UBaseType_t;
typedef uint32_t      TickType_t;

// Host tests run in one thread
typedef struct { int unused; } portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED { 0 }
#ifndef taskENTER_CRITICAL
#define taskENTER_CRITICAL(mux) ((void)(mux))
#define taskEXIT_CRITICAL(mux)  ((void)(mux))
#endif
