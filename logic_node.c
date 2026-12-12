/* logic_node.c -- see logic_node.h. */
#include "logic_node.h"

#include <string.h>

#define NOT_LISTED 0xFF                 /* LOGIC_NODE_EVENTS is one less than a byte can count */
#define EVENTS_PER_RUN 8                /* so that loop() gets back to the bus soon */
#define DEFAULT_WAIT_SECONDS 3

/* Values of At Startup (6). */
enum { REMEMBER_ONLY, ASK, ASK_THEN_REPEAT };

/* State on the status page (7.4). */
enum { STATUS_STARTING, STATUS_ASKING, STATUS_RUNNING, STATUS_STOPPED };

/* -------------------------------------------------------- stored numbers */

static uint64_t getNumber(const uint8_t *bytes, int count)
{
    uint64_t number = 0;
    while (count--) number = number << 8 | *bytes++;
    return number;
}

static void putNumber(uint8_t *bytes, int count, uint64_t number)
{
    while (count--) {
        bytes[count] = (uint8_t)number;
        number >>= 8;
    }
}

/* ------------------------------------------------------------- defaults */

void LogicNode_loadDefaults(LogicSettings *settings, uint64_t nodeId)
{
    const uint64_t base = nodeId << 16;

    memset(settings, 0, sizeof *settings);
    memcpy(settings->name, "Southern Piedmont", 17);
    memcpy(settings->description, "Logic Node", 10);
    settings->resetControl = 238;       /* Normal Operation */
    settings->atStartup = ASK;
    settings->waitSeconds = DEFAULT_WAIT_SECONDS;

    /* The fixed numbers of 7.3. A received circuit's Link stays blank. */
    for (int i = 0; i < 16; i++) {
        putNumber(settings->line[i].onEvent, 8, base + 0x0100 + i * 2);
        putNumber(settings->line[i].offEvent, 8, base + 0x0100 + i * 2 + 1);
    }
    for (int c = 0; c < 8; c++)
        for (int speed = 0; speed < 8; speed++)
            putNumber(settings->circuitSent[c].event[speed], 8, base + 0x0200 + c * 8 + speed);
    for (int i = 0; i < LOGIC_NODE_CONDITIONALS; i++) {
        LogicStoredConditional *conditional = &settings->conditional[i];
        const uint64_t first = base + 0x1000 + i * 8;
        putNumber(conditional->variable1.trueEvent, 8, first);
        putNumber(conditional->variable1.falseEvent, 8, first + 1);
        putNumber(conditional->variable2.trueEvent, 8, first + 2);
        putNumber(conditional->variable2.falseEvent, 8, first + 3);
        for (int a = 0; a < 4; a++) putNumber(conditional->action[a].event, 8, first + 4 + a);
        conditional->whenFalse = LOGIC_EVALUATE;
    }
}

/* -------------------------------------------------------- the event lists */

static uint8_t find(const LogicEventList *list, uint64_t event)
{
    for (uint8_t i = 0; i < list->count; i++)
        if (list->event[i] == event) return i;
    return NOT_LISTED;
}

/* Lists an event, once however many settings use it, and returns where it is. */
static uint8_t listEvent(LogicNode *node, LogicEventList *list, uint64_t event)
{
    if (event == 0) return NOT_LISTED;
    uint8_t at = find(list, event);
    if (at != NOT_LISTED) return at;
    if (list->count == LOGIC_NODE_EVENTS) {
        node->notListed++;
        return NOT_LISTED;
    }
    at = list->count++;
    list->event[at] = event;
    list->state[at] = LOGIC_NONE;
    return at;
}

/* Marks what was not in the list before, or was but has not been announced yet. */
static void markNew(LogicNode *node, LogicEventList *list)
{
    for (uint8_t i = 0; i < list->count; i++) {
        const uint8_t before = find(&node->previous, list->event[i]);
        list->isNew[i] = before == NOT_LISTED || node->previous.isNew[before];
        node->announcing |= list->isNew[i];
    }
}

/* A track circuit the library can list as one range, which must start at a multiple of eight. */
static void listCircuit(LogicNode *node, uint64_t link)
{
    if (link % 8) {
        for (int speed = 0; speed < 8; speed++) listEvent(node, &node->consumed, link + speed);
        return;
    }
    for (uint8_t c = 0; c < node->circuitCount; c++)
        if (node->circuit[c] == link) return;
    node->circuit[node->circuitCount++] = link;
}

static void listConsumed(LogicNode *node)
{
    uint64_t circuitBefore[LOGIC_TRACK_CIRCUITS];
    bool wasNew[LOGIC_TRACK_CIRCUITS];
    const uint8_t countBefore = node->circuitCount;

    memcpy(circuitBefore, node->circuit, sizeof circuitBefore);
    memcpy(wasNew, node->circuitIsNew, sizeof wasNew);
    node->previous = node->consumed;
    node->consumed.count = 0;
    node->circuitCount = 0;

    for (int c = 0; c < LOGIC_TRACK_CIRCUITS; c++)
        if (node->engine.link[c]) listCircuit(node, node->engine.link[c]);
    for (int i = 0; i < LOGIC_NODE_CONDITIONALS; i++) {
        const LogicConditional *conditional = &node->engine.conditional[i];
        for (int v = 0; v < 2; v++) {
            const LogicVariable *variable = &conditional->variable[v];
            const bool used = conditional->group != LOGIC_GROUP_BLOCKED
                              && LogicEngine_usesVariable(conditional, v) && variable->source == LOGIC_SOURCE_EVENTS;
            node->variableAt[i][v][0] = used ? listEvent(node, &node->consumed, variable->falseEvent) : NOT_LISTED;
            node->variableAt[i][v][1] = used ? listEvent(node, &node->consumed, variable->trueEvent) : NOT_LISTED;
        }
    }

    markNew(node, &node->consumed);
    for (uint8_t c = 0; c < node->circuitCount; c++) {
        node->circuitIsNew[c] = true;
        for (uint8_t b = 0; b < countBefore; b++)
            if (circuitBefore[b] == node->circuit[c]) node->circuitIsNew[c] = wasNew[b];
        node->announcing |= node->circuitIsNew[c];
    }
}

static void listProduced(LogicNode *node)
{
    node->previous = node->produced;
    node->produced.count = 0;
    for (int i = 0; i < LOGIC_NODE_CONDITIONALS; i++) {
        const LogicConditional *conditional = &node->engine.conditional[i];
        for (int a = 0; a < 4; a++) {
            const LogicAction *action = &conditional->action[a];
            const bool used = conditional->group != LOGIC_GROUP_BLOCKED && action->send != LOGIC_DONT_SEND;
            node->actionAt[i][a] = used ? listEvent(node, &node->produced, action->event) : NOT_LISTED;
        }
    }
    markNew(node, &node->produced);
}

/* What one setting says about its event. Where several share it, Valid wins, then Invalid. */
static void addState(LogicEventList *list, uint8_t at, uint8_t state)
{
    if (at == NOT_LISTED || state == LOGIC_NONE || list->state[at] == LOGIC_TRUE) return;
    list->state[at] = state;
}

/* The states other nodes get when they ask (6): of a variable, and of an outcome that stands. */
static void updateStates(LogicNode *node)
{
    memset(node->consumed.state, LOGIC_NONE, sizeof node->consumed.state);
    memset(node->produced.state, LOGIC_NONE, sizeof node->produced.state);

    for (int c = 0; c < LOGIC_TRACK_CIRCUITS; c++) {
        const uint64_t link = node->engine.link[c];
        if (link % 8 == 0 || node->engine.speed[c] >= 8) continue;
        for (int speed = 0; speed < 8; speed++)
            addState(&node->consumed, find(&node->consumed, link + speed), node->engine.speed[c] == speed);
    }
    for (uint8_t i = 0; i < LOGIC_NODE_CONDITIONALS; i++) {
        if (node->engine.conditional[i].group == LOGIC_GROUP_BLOCKED) continue;
        const LogicStatus status = LogicEngine_status(&node->engine, i);
        const uint8_t variable[2] = { status.variable1, status.variable2 };
        for (int v = 0; v < 2; v++) {
            if (variable[v] == LOGIC_NONE) continue;
            addState(&node->consumed, node->variableAt[i][v][0], variable[v] == LOGIC_FALSE);
            addState(&node->consumed, node->variableAt[i][v][1], variable[v] == LOGIC_TRUE);
        }
        for (uint8_t a = 0; a < 4; a++)
            if (LogicEngine_actionStands(&node->engine, i, a)) addState(&node->produced, node->actionAt[i][a], LOGIC_TRUE);
    }
}

/* ------------------------------------------------------------- settings */

static void applySettings(LogicNode *node)
{
    for (uint8_t c = 0; c < LOGIC_TRACK_CIRCUITS; c++)
        LogicEngine_setTrackCircuit(&node->engine, c, getNumber(node->settings->circuitReceived[c].link, 8));
    for (uint8_t i = 0; i < LOGIC_NODE_CONDITIONALS; i++)
        LogicEngine_loadConditional(&node->engine, i, (const uint8_t *)&node->settings->conditional[i]);
    node->notListed = 0;
    listConsumed(node);
    listProduced(node);
    node->settingsWaiting = node->settingsDone = false;
}

void LogicNode_settingsWritten(LogicNode *node, uint32_t now)
{
    node->settingsWaiting = true;
    node->settingsWrittenAt = now;
}

void LogicNode_settingsDone(LogicNode *node)
{
    node->settingsDone = node->settingsWaiting;
}

/* --------------------------------------------------- saved states (8.3) */

/* A record is a sequence number, the engine's states, 16 spare bytes and a CRC of all of it. */
#define STATES_AT 4
#define CRC_AT (LOGIC_RECORD_BYTES - 4)

static uint32_t crc32(const uint8_t *bytes, int count)
{
    uint32_t crc = 0xFFFFFFFF;
    while (count--) {
        crc ^= *bytes++;
        for (int bit = 0; bit < 8; bit++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320 : 0);
    }
    return ~crc;
}

/* Finds the newest good record. The next one goes in the place after it, which holds the oldest. */
static void restoreStates(LogicNode *node, const uint8_t *records)
{
    const uint8_t *newest = NULL;
    for (uint8_t r = 0; r < LOGIC_RECORDS; r++) {
        const uint8_t *record = records + r * LOGIC_RECORD_BYTES;
        if (getNumber(record + CRC_AT, 4) != crc32(record, CRC_AT)) continue;
        const uint32_t sequence = (uint32_t)getNumber(record, 4);
        if (newest && (int32_t)(sequence - node->sequence) <= 0) continue;
        newest = record;
        node->sequence = sequence;
        node->slot = (r + 1) % LOGIC_RECORDS;
    }
    if (newest) LogicEngine_restoreStates(&node->engine, newest + STATES_AT);
    node->engine.statesChanged = false;
}

static void startRecord(LogicNode *node)
{
    memset(node->record, 0, sizeof node->record);
    putNumber(node->record, 4, node->sequence + 1);
    LogicEngine_saveStates(&node->engine, node->record + STATES_AT);
    putNumber(node->record + CRC_AT, 4, crc32(node->record, CRC_AT));
    node->saving = true;
    node->unsaved = false;
    node->page = 0;
}

/*
 * Saves the states a while after they change, one page per call because the chip is slow. Not
 * before startup is done: variables the answers had changed would be saved before anything was
 * evaluated, and after a power cut then, the same answers would no longer be a change.
 */
static void saveStates(LogicNode *node, uint32_t now)
{
    if (node->engine.phase != LOGIC_RUNNING) return;
    if (node->engine.statesChanged) {
        node->engine.statesChanged = false;
        if (!node->unsaved) node->firstChangeAt = now;
        node->unsaved = true;
        node->lastChangeAt = now;
    }

    if (node->saving) {
        const uint16_t at = node->page * LOGIC_PAGE_BYTES;
        if (!node->hooks->save((uint16_t)(node->slot * LOGIC_RECORD_BYTES + at), node->record + at)) {
            if (node->failedSaves < UINT8_MAX) node->failedSaves++;
            node->saving = false;
            node->unsaved = true;                                   /* again, after the usual wait */
            node->firstChangeAt = node->lastChangeAt = now;
        } else if (++node->page == LOGIC_RECORD_BYTES / LOGIC_PAGE_BYTES) {
            node->saving = false;
            node->sequence++;
            node->slot = (node->slot + 1) % LOGIC_RECORDS;
        }
        return;
    }

    if (!node->unsaved || !LogicEngine_idle(&node->engine)) return;
    if (now - node->lastChangeAt >= LOGIC_SAVE_AFTER_MS || now - node->firstChangeAt >= LOGIC_SAVE_LATEST_MS)
        startRecord(node);
}

/* ------------------------------------------------- startup and the bus */

static bool sendReport(void *context, uint64_t event)
{
    const LogicNode *node = context;
    return node->online && node->hooks->send(LOGIC_REPORT_EVENT, event, LOGIC_NONE);
}

void LogicNode_init(LogicNode *node, const LogicSettings *settings, const uint8_t *records, uint8_t chipKb,
                    const LogicNodeHooks *hooks)
{
    memset(node, 0, sizeof *node);
    node->settings = settings;
    node->hooks = hooks;
    node->chipKb = chipKb;
    LogicEngine_init(&node->engine, LOGIC_NODE_CONDITIONALS, sendReport, node);
    node->stopped = records == NULL;
    if (node->stopped) return;
    applySettings(node);
    restoreStates(node, records);
    updateStates(node);
    hooks->publish(node);
}

void LogicNode_online(LogicNode *node, uint32_t now)
{
    if (node->stopped || node->online) return;
    node->online = true;
    node->lastMessageAt = now;

    /* The library announced the lists while it logged in. */
    memset(node->consumed.isNew, 0, sizeof node->consumed.isNew);
    memset(node->produced.isNew, 0, sizeof node->produced.isNew);
    memset(node->circuitIsNew, 0, sizeof node->circuitIsNew);
    node->announcing = false;

    if (node->settings->atStartup == REMEMBER_ONLY) LogicEngine_start(&node->engine, false);
    else LogicEngine_ask(&node->engine);
}

void LogicNode_event(LogicNode *node, uint64_t event)
{
    if (!node->stopped) LogicEngine_event(&node->engine, event);
}

void LogicNode_answer(LogicNode *node, uint64_t event)
{
    if (!node->stopped) LogicEngine_answer(&node->engine, event);
}

/* The events to ask about, one by one: the track circuits' and then the variables'. 0 after the last. */
static uint64_t questionAt(const LogicNode *node, uint16_t n)
{
    if (n < node->circuitCount * 8) return node->circuit[n / 8] + n % 8;
    n -= node->circuitCount * 8;
    return n < node->consumed.count ? node->consumed.event[n] : 0;
}

static void askLayout(LogicNode *node, uint32_t now)
{
    if (node->engine.phase != LOGIC_ASKING || now - node->lastMessageAt < LOGIC_MESSAGE_GAP_MS) return;

    const uint64_t event = questionAt(node, node->question);
    if (event) {
        if (!node->hooks->send(LOGIC_ASK_PRODUCER, event, LOGIC_NONE)) return;
        node->question++;
        node->lastMessageAt = now;
        return;
    }
    const uint8_t seconds = node->settings->waitSeconds;
    const uint32_t wait = seconds >= 1 && seconds <= 60 ? seconds : DEFAULT_WAIT_SECONDS;
    if (now - node->lastMessageAt >= wait * 1000)
        LogicEngine_start(&node->engine, node->settings->atStartup == ASK_THEN_REPEAT);
}

static bool announceFrom(LogicNode *node, LogicEventList *list, LogicMessage message, uint32_t now)
{
    for (uint8_t i = 0; i < list->count; i++) {
        if (!list->isNew[i]) continue;
        if (node->hooks->send(message, list->event[i], list->state[i])) {
            list->isNew[i] = false;
            node->lastMessageAt = now;
        }
        return true;
    }
    return false;
}

/* Tells the other nodes about events that new settings brought, one per call. */
static void announce(LogicNode *node, uint32_t now)
{
    if (!node->announcing || now - node->lastMessageAt < LOGIC_MESSAGE_GAP_MS) return;
    for (uint8_t c = 0; c < node->circuitCount; c++) {
        if (!node->circuitIsNew[c]) continue;
        if (node->hooks->send(LOGIC_SAY_CONSUMER_OF_8, node->circuit[c], LOGIC_NONE)) {
            node->circuitIsNew[c] = false;
            node->lastMessageAt = now;
        }
        return;
    }
    node->announcing = announceFrom(node, &node->consumed, LOGIC_SAY_CONSUMER, now)
                       || announceFrom(node, &node->produced, LOGIC_SAY_PRODUCER, now);
}

void LogicNode_run(LogicNode *node, uint32_t now)
{
    if (node->stopped) return;

    bool changed = false;
    if (node->settingsDone || (node->settingsWaiting && now - node->settingsWrittenAt >= LOGIC_SETTLE_MS)) {
        applySettings(node);
        changed = true;
    }
    changed |= LogicEngine_run(&node->engine, now, EVENTS_PER_RUN);
    if (changed) {
        updateStates(node);
        node->hooks->publish(node);
    }
    if (node->online) {
        askLayout(node, now);
        announce(node, now);
    }
    saveStates(node, now);
}

/* --------------------------------------------------- the status page (7.4) */

static uint8_t statusState(const LogicNode *node)
{
    if (node->stopped) return STATUS_STOPPED;
    if (node->engine.phase == LOGIC_STARTING) return STATUS_STARTING;
    return node->engine.phase == LOGIC_RUNNING ? STATUS_RUNNING : STATUS_ASKING;
}

void LogicNode_readStatus(LogicNode *node, uint32_t offset, uint8_t *bytes, uint16_t count)
{
    uint8_t *page = node->status;
    uint8_t inUse = 0;

    for (uint8_t i = 0; i < LOGIC_NODE_CONDITIONALS; i++) {
        uint8_t *at = page + LOGIC_STATUS_HEADER + i * 8;
        const LogicStatus status = LogicEngine_status(&node->engine, i);
        if (node->engine.conditional[i].group != LOGIC_GROUP_BLOCKED) inUse++;
        at[0] = status.variable1;
        at[1] = status.variable2;
        at[2] = status.value;
        at[3] = status.outcome;
        putNumber(at + 4, 4, status.delayLeftMs);
    }
    page[0] = statusState(node);
    page[1] = inUse;
    putNumber(page + 2, 2, (uint16_t)(node->consumed.count + node->circuitCount * 8));
    putNumber(page + 4, 2, node->produced.count);
    putNumber(page + 6, 2, node->notListed);
    putNumber(page + 8, 2, node->engine.eventsLost);
    page[10] = node->engine.chainStopped;
    page[11] = node->engine.ratePaused;
    page[12] = page[13] = 255;          /* the fast clock: phase L3 */
    page[14] = node->failedSaves;
    page[15] = node->chipKb;
    putNumber(page + 16, 8, node->engine.lastEvent);

    memcpy(bytes, page + offset, count);
}
