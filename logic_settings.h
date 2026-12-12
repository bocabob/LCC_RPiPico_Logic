/*
 * logic_settings.h -- the Logic node's settings as they are stored: configuration space 253 from
 * address 0, the same bytes in memory and on the settings chip. The layout is section 7 of
 * LCC_RPiPico_Common/logic_node_spec.md. CDI.xml shows it to JMRI, and config_mem_helper.cpp checks
 * at compile time that the two agree.
 *
 * Numbers of more than one byte are stored high byte first, as LCC does, so they are byte arrays
 * here. Plain C with no Arduino or LCC includes: logic_node.c and its PC tests use it too.
 */
#ifndef LOGIC_SETTINGS_H
#define LOGIC_SETTINGS_H

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

#define LOGIC_NODE_CONDITIONALS 64      /* what a 32 KB chip holds (7.1) */

typedef struct {
    uint8_t trigger, source, speed, number;
    uint8_t trueEvent[8], falseEvent[8];
} LogicStoredVariable;

typedef struct {
    uint8_t send;
    uint8_t event[8];
} LogicStoredAction;

typedef struct {
    char description[32];
    uint8_t group;
    LogicStoredVariable variable1;
    uint8_t function;
    LogicStoredVariable variable2;
    uint8_t whenTrue, whenFalse;
    uint8_t delay[2], delayUnits, retriggerable;
    LogicStoredAction action[4];
} LogicStoredConditional;

typedef struct {
    char name[63], description[64];
    uint8_t resetControl;

    uint8_t atStartup, waitSeconds;
    uint8_t clock;                      /* phase L3: not used yet, and not in CDI.xml */
    uint8_t spare1[13];

    struct {
        char description[16];
        uint8_t link[8];
    } circuitReceived[8];
    struct {
        char description[16];
        uint8_t event[8][8];            /* one for each speed */
    } circuitSent[8];

    struct {                            /* phase L3: not used yet, and not in CDI.xml */
        char description[16];
        uint8_t fromHour, fromMinute, untilHour, untilMinute, spare[4];
    } clockTime[8];
    struct {                            /* phase L3: not used yet, and not in CDI.xml */
        char description[16];
        uint8_t function, time[2], spare[5];
        uint8_t onEvent[8], offEvent[8];
    } line[16];

    uint8_t spare2[240];
    LogicStoredConditional conditional[LOGIC_NODE_CONDITIONALS];
} LogicSettings;

/* The map of 7.1. Nothing here may move once a node is in use. */
static_assert(offsetof(LogicSettings, resetControl) == 127, "Reset Control");
static_assert(offsetof(LogicSettings, atStartup) == 128, "logic settings");
static_assert(offsetof(LogicSettings, circuitReceived) == 144, "track circuits received");
static_assert(offsetof(LogicSettings, circuitSent) == 336, "track circuits sent");
static_assert(offsetof(LogicSettings, clockTime) == 976, "clock times");
static_assert(offsetof(LogicSettings, line) == 1168, "lines");
static_assert(offsetof(LogicSettings, conditional) == 2048, "conditionals");
static_assert(sizeof(LogicStoredConditional) == 116, "one conditional");
static_assert(sizeof(LogicSettings) == 9472, "the end of the settings");

/* The four saved state records (8.3), on the chip but not in CDI.xml. */
#define LOGIC_RECORDS_ADDRESS 32128
#define LOGIC_RECORDS 4
#define LOGIC_RECORD_BYTES 128

/* The live status page (7.4): read-only, from memory, above any chip's addresses. */
#define LOGIC_STATUS_ADDRESS 0x100000
#define LOGIC_STATUS_HEADER 32
#define LOGIC_STATUS_BYTES (LOGIC_STATUS_HEADER + 8 * LOGIC_NODE_CONDITIONALS)

#endif
