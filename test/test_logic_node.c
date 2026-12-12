/*
 * test_logic_node.c -- tests of logic_node.c with the engine, on a PC. Run them with run_tests.py.
 * The bus, the clock and the settings chip are simulated here. What the LCC library and the board do
 * is not covered: that is what the bench steps in the README are for.
 *
 * Event IDs are short names packed into 64 bits, as in the engine's tests. play() takes a script of
 * "input:output" pairs. An input is an event from the bus, or a time in milliseconds to wait until;
 * the output is what must go out on the bus because of it, with commas in between. What goes out
 * while waiting is written with its time, "GRN@2500". A question to the layout (Identify Producer)
 * is written "?Bocc"; announcements are "+Bocc" for consumed and "*RED" for produced events.
 */
#include "../logic_node.h"

#include <string.h>

int putchar(int c);

#define NODE_ID 0x050101019422u

static LogicSettings settings;
static LogicNode node;
static uint8_t chip[LOGIC_RECORDS * LOGIC_RECORD_BYTES];
static int pagesUntilPowerCut;          /* writes after this many are lost; -1 is never */
static bool chipWorks;
static int pageWrites, publishes;
static bool busHasRoom;
static uint32_t now;
static int used;                        /* conditionals added */

static char sent[8000];
static unsigned sentLength;
static bool showTimes;
static const char *testName;
static int checks, failures;

/* -------------------------------------------------------------- results */

static void print(const char *text)
{
    while (*text) putchar(*text++);
}

static void printNumber(unsigned long number)
{
    if (number > 9) printNumber(number / 10);
    putchar((int)('0' + number % 10));
}

static void append(char c)
{
    if (sentLength < sizeof sent - 1) sent[sentLength++] = c;
    sent[sentLength] = 0;
}

static void appendNumber(uint32_t number)
{
    if (number > 9) appendNumber(number / 10);
    append((char)('0' + number % 10));
}

static void check(const char *what, const char *expected)
{
    checks++;
    if (strcmp(sent, expected) != 0) {
        failures++;
        print("FAILED  "); print(testName); print("\n    at "); print(what);
        print("\n    expected  "); print(*expected ? expected : "nothing");
        print("\n    got       "); print(*sent ? sent : "nothing"); putchar('\n');
    }
    sentLength = 0;
    sent[0] = 0;
}

static void checkNumber(const char *what, unsigned long got, unsigned long expected)
{
    checks++;
    if (got == expected) return;
    failures++;
    print("FAILED  "); print(testName); print("\n    "); print(what);
    print(": expected "); printNumber(expected); print(", got "); printNumber(got); putchar('\n');
}

/* ------------------------------------------------------- bus and chip */

static uint64_t eventId(const char *name)
{
    uint64_t event = 0;
    int shift = 56;
    for (; name && *name && *name != '+' && *name != ':'; name++, shift -= 8) event |= (uint64_t)(uint8_t)*name << shift;
    if (name && *name == '+') event += (uint64_t)(name[1] - '0');
    return event;
}

static bool sendToBus(LogicMessage message, uint64_t event, uint8_t state)
{
    if (!busHasRoom) return false;
    if (sentLength) append(',');
    if (message == LOGIC_ASK_PRODUCER) append('?');
    if (message == LOGIC_SAY_CONSUMER || message == LOGIC_SAY_CONSUMER_OF_8) append('+');
    if (message == LOGIC_SAY_PRODUCER) append('*');
    for (int shift = 56; shift >= 0; shift -= 8) {
        const uint8_t c = (uint8_t)(event >> shift);
        if (c >= ' ') append((char)c);
        else if (c) { append('+'); append((char)('0' + c)); }
    }
    if (message == LOGIC_SAY_CONSUMER_OF_8) { append('/'); append('8'); }
    if (message >= LOGIC_SAY_CONSUMER && state != LOGIC_NONE) append(state == LOGIC_TRUE ? '!' : '-');
    if (showTimes) { append('@'); appendNumber(now); }
    return true;
}

static void countPublish(const LogicNode *which)
{
    if (which == &node) publishes++;
}

static bool savePage(uint16_t offset, const uint8_t bytes[LOGIC_PAGE_BYTES])
{
    if (!chipWorks) return false;
    pageWrites++;
    if (pagesUntilPowerCut == 0) return true;
    if (pagesUntilPowerCut > 0) pagesUntilPowerCut--;
    memcpy(chip + offset, bytes, LOGIC_PAGE_BYTES);
    return true;
}

static const LogicNodeHooks hooks = { sendToBus, countPublish, savePage };

/* ------------------------------------------------------------ settings */

typedef struct { const char *yes, *no; int trigger, source, speed, number; } Variable;
typedef struct { int send; const char *event; } Action;
typedef struct {
    int group, function, whenTrue, whenFalse, delay, units, retrigger;
    Variable v1, v2;
    Action actions[4];
} Settings;

static void putEvent(uint8_t *bytes, uint64_t event)
{
    for (int i = 0; i < 8; i++) bytes[i] = (uint8_t)(event >> (56 - 8 * i));
}

static void putVariable(LogicStoredVariable *stored, const Variable *variable)
{
    stored->trigger = (uint8_t)variable->trigger;
    stored->source = (uint8_t)variable->source;
    stored->speed = (uint8_t)variable->speed;
    stored->number = (uint8_t)variable->number;
    putEvent(stored->trueEvent, eventId(variable->yes));
    putEvent(stored->falseEvent, eventId(variable->no));
}

static void store(int index, const Settings *s)
{
    LogicStoredConditional *stored = &settings.conditional[index];
    stored->group = (uint8_t)s->group;
    stored->function = (uint8_t)s->function;
    putVariable(&stored->variable1, &s->v1);
    putVariable(&stored->variable2, &s->v2);
    stored->whenTrue = (uint8_t)s->whenTrue;
    stored->whenFalse = (uint8_t)s->whenFalse;
    stored->delay[0] = (uint8_t)(s->delay >> 8);
    stored->delay[1] = (uint8_t)s->delay;
    stored->delayUnits = (uint8_t)s->units;
    stored->retriggerable = (uint8_t)s->retrigger;
    for (int a = 0; a < 4; a++) {
        stored->action[a].send = (uint8_t)s->actions[a].send;
        putEvent(stored->action[a].event, eventId(s->actions[a].event));
    }
}

#define SETTINGS(...) (&(Settings){ .group = LOGIC_GROUP_LAST, .function = LOGIC_V1_ONLY, .whenFalse = LOGIC_EVALUATE, __VA_ARGS__ })
#define ADD(...) store(used++, SETTINGS(__VA_ARGS__))
#define GROUP .group = LOGIC_GROUP_GROUP
#define SEND(...) .actions = { __VA_ARGS__ }
#define NOW(name) { LOGIC_IMMEDIATELY, name }
#define LATER(name) { LOGIC_AFTER_DELAY, name }

static void addMast(void)
{
    ADD(GROUP, .v1 = { "Bocc", "Bclr" }, SEND(NOW("RED")));
    ADD(GROUP, .v1 = { "Cocc", "Cclr" }, SEND(NOW("YEL")));
    ADD(.function = LOGIC_NULL, SEND(NOW("GRN")));
}

/* ------------------------------------------------------------- the node */

#define STEP_MS 5                       /* how often loop() runs, in these tests. What starts in one run
                                           is evaluated in the next, 5 ms later. */

static void newTest(const char *name)
{
    testName = name;
    LogicNode_loadDefaults(&settings, NODE_ID);
    settings.atStartup = 0;             /* most tests need no startup questions */
    memset(chip, 0xFF, sizeof chip);
    chipWorks = busHasRoom = true;
    pagesUntilPowerCut = -1;
    used = 0;
    now = 1000;
    showTimes = false;
    sentLength = 0;
    sent[0] = 0;
}

static void boot(void)
{
    LogicNode_init(&node, &settings, chip, 32, &hooks);
    LogicNode_online(&node, now);
    LogicNode_run(&node, now);
}

static void wait(uint32_t until)
{
    while (now < until) {
        now += STEP_MS;
        LogicNode_run(&node, now);
    }
}

/* The power comes back, and everything in memory is gone. The clock starts again at 1000. */
static void powerCut(void)
{
    pagesUntilPowerCut = -1;
    now = 1000;
    boot();
}

static void play(const char *script)
{
    char expected[600];
    while (*script) {
        const char *input = script;
        unsigned n = 0;
        uint32_t until = 0;
        while (*script != ':') {
            until = until * 10 + (uint32_t)(*script - '0');
            script++;
        }
        for (script++; *script && *script != ' '; script++) expected[n++] = *script;
        expected[n] = 0;
        while (*script == ' ') script++;

        showTimes = *input >= '0' && *input <= '9';
        if (showTimes) {
            wait(until);
        } else {
            LogicNode_event(&node, eventId(input));
            LogicNode_run(&node, now);
        }
        check(input, expected);
    }
}

static uint8_t stateOf(const LogicEventList *list, const char *name)
{
    for (int i = 0; i < list->count; i++)
        if (list->event[i] == eventId(name)) return list->state[i];
    return 99;
}

/* ---------------------------------------------------------------- tests */

static uint64_t eventAt(uint32_t address)
{
    uint64_t event = 0;
    for (int i = 0; i < 8; i++) event = event << 8 | ((const uint8_t *)&settings)[address + (uint32_t)i];
    return event;
}

static void testDefaults(void)
{
    newTest("Defaults");
    LogicNode_loadDefaults(&settings, NODE_ID);
    const uint64_t base = (uint64_t)NODE_ID << 16;
    checkNumber("line 1 On", eventAt(1168 + 24) == base + 0x0100, 1);
    checkNumber("line 16 Off", eventAt(1168 + 15 * 40 + 32) == base + 0x011F, 1);
    checkNumber("circuit 8 Clear", eventAt(336 + 7 * 80 + 16 + 56) == base + 0x023F, 1);
    checkNumber("circuit 1 Link is blank", eventAt(144 + 16) == 0, 1);
    checkNumber("conditional 1, V1 true", eventAt(2048 + 37) == base + 0x1000, 1);
    checkNumber("conditional 1, V2 false", eventAt(2048 + 66) == base + 0x1003, 1);
    checkNumber("conditional 64, action 4", eventAt(2048 + 63 * 116 + 108) == base + 0x1000 + 63 * 8 + 7, 1);
    checkNumber("At Startup", settings.atStartup, 1);
    checkNumber("wait", settings.waitSeconds, 3);
    checkNumber("Action when False", settings.conditional[63].whenFalse, LOGIC_EVALUATE);

    boot();
    checkNumber("consumed", node.consumed.count, 0);
    checkNumber("produced", node.produced.count, 0);
    showTimes = true;
    wait(6000);
    check("nothing to say", "");
    checkNumber("running after the wait", node.engine.phase, LOGIC_RUNNING);
}

static void testMast(void)
{
    newTest("Mast");
    addMast();
    boot();
    checkNumber("consumed", node.consumed.count, 4);
    checkNumber("produced", node.produced.count, 3);
    checkNumber("Bocc before", stateOf(&node.consumed, "Bocc"), LOGIC_NONE);
    play("Bclr:GRN Cocc:YEL Bocc:RED Cclr: other: Bclr:GRN Cocc:YEL");
    checkNumber("Bocc", stateOf(&node.consumed, "Bocc"), LOGIC_FALSE);
    checkNumber("Bclr", stateOf(&node.consumed, "Bclr"), LOGIC_TRUE);
    checkNumber("Cocc", stateOf(&node.consumed, "Cocc"), LOGIC_TRUE);
    checkNumber("RED", stateOf(&node.produced, "RED"), LOGIC_NONE);
    checkNumber("YEL", stateOf(&node.produced, "YEL"), LOGIC_TRUE);
    checkNumber("GRN", stateOf(&node.produced, "GRN"), LOGIC_NONE);
}

static void addGate(void)
{
    ADD(.v1 = { "APP", "CLR" }, .whenFalse = LOGIC_SEND_EXIT, .delay = 3000,
        SEND({ LOGIC_IMMEDIATE_IF_TRUE, "FLASH_ON" }, { LOGIC_DELAYED_IF_TRUE, "GATE_DN" },
             { LOGIC_IMMEDIATE_IF_FALSE, "GATE_UP" }));
    ADD(.v1 = { "APP", "CLR" }, .whenFalse = LOGIC_SEND_EXIT, .delay = 4, .units = LOGIC_SECONDS,
        SEND({ LOGIC_DELAYED_IF_FALSE, "FLASHOFF" }));
    ADD(.v1 = { "APP", "CLR", LOGIC_TRIGGER_MATCH }, .delay = 30, .units = LOGIC_SECONDS, .retrigger = 1,
        SEND({ LOGIC_DELAYED_IF_TRUE, "CLR" }));
}

static void testGate(void)
{
    newTest("Crossing gate, normal");
    addGate();
    boot();
    checkNumber("APP and CLR once each", node.consumed.count, 2);
    play("APP:FLASH_ON");
    checkNumber("GATE_DN, still to come", stateOf(&node.produced, "GATE_DN"), LOGIC_NONE);
    play("11000:GATE_DN@4000");
    checkNumber("GATE_DN, sent", stateOf(&node.produced, "GATE_DN"), LOGIC_TRUE);
    play("CLR:GATE_UP 60000:FLASHOFF@15000");

    newTest("Crossing gate, the train backs out");
    addGate();
    boot();
    play("APP:FLASH_ON 60000:GATE_DN@4000,CLR@31000,GATE_UP@31000,FLASHOFF@35000");
}

static void testSettings(void)
{
    newTest("Settings take effect after a while");
    boot();
    addMast();
    LogicNode_settingsWritten(&node, now);
    wait(2500);
    LogicNode_settingsWritten(&node, now);
    play("5495:");
    checkNumber("not yet", node.consumed.count, 0);
    play("6000:+Bclr@5500,+Bocc@5510,+Cclr@5520,+Cocc@5530,*RED@5540,*YEL@5550,*GRN@5560");
    play("Bocc:RED");

    newTest("Settings take effect at once when JMRI is done");
    boot();
    addMast();
    LogicNode_settingsWritten(&node, now);
    LogicNode_settingsDone(&node);
    play("Bocc:RED 1100:+Bclr-@1010,+Bocc!@1020,+Cclr@1030,+Cocc@1040,*RED!@1050,*YEL@1060,*GRN@1070");

    newTest("Only new events are announced, and only edited conditionals lose their states");
    addMast();
    ADD(.v1 = { "A", "a" }, .delay = 2000, SEND(LATER("X")));
    boot();
    play("Bclr:GRN A:");
    putEvent(settings.conditional[1].variable1.trueEvent, eventId("Docc"));
    LogicNode_settingsWritten(&node, now);
    LogicNode_settingsDone(&node);
    play("5000:+Docc@1010,X@3000");
    checkNumber("Bclr is still known", stateOf(&node.consumed, "Bclr"), LOGIC_TRUE);
    play("Cocc: Docc:YEL");
    LogicNode_settingsDone(&node);
    play("6000:");

    newTest("An edit before the last one was announced");
    boot();
    addMast();
    LogicNode_settingsWritten(&node, now);
    LogicNode_settingsDone(&node);
    play("1020:+Bclr@1010,+Bocc@1020");
    ADD(.v1 = { "A", 0 }, SEND(NOW("X")));
    LogicNode_settingsWritten(&node, now);
    LogicNode_settingsDone(&node);
    play("2000:+Cclr@1030,+Cocc@1040,+A@1050,*RED@1060,*YEL@1070,*GRN@1080,*X@1090");

    newTest("A busy bus");
    addMast();
    boot();
    busHasRoom = false;
    play("Bocc:");
    busHasRoom = true;
    play("1005:RED@1005");

    newTest("What is not in use is not listed");
    ADD(.group = LOGIC_GROUP_BLOCKED, .v1 = { "A", "a" }, SEND(NOW("X")));
    ADD(.v1 = { "B", "b" }, .v2 = { "C", "c" }, SEND(NOW("Y"), { LOGIC_DONT_SEND, "Z" }));
    ADD(.v1 = { "D", "d", .source = LOGIC_SOURCE_CONDITIONAL, .number = 2 }, SEND(NOW("Y")));
    boot();
    checkNumber("consumed", node.consumed.count, 2);
    checkNumber("produced", node.produced.count, 1);
}

static void testCircuits(void)
{
    newTest("Track circuits");
    putEvent(settings.circuitReceived[0].link, eventId("RX"));
    putEvent(settings.circuitReceived[1].link, eventId("RX"));
    putEvent(settings.circuitReceived[2].link, eventId("TX+3"));
    ADD(.v1 = { .source = LOGIC_SOURCE_CIRCUIT_1, .speed = 5 }, SEND(NOW("APPR")));
    settings.atStartup = 1;
    boot();
    checkNumber("one range", node.circuitCount, 1);
    checkNumber("and eight events", node.consumed.count, 8);
    play("1200:?RX@1010,?RX+1@1020,?RX+2@1030,?RX+3@1040,?RX+4@1050,?RX+5@1060,?RX+6@1070,?RX+7@1080,"
         "?TX+3@1090,?TX+4@1100,?TX+5@1110,?TX+6@1120,?TX+7@1130,?TX+8@1140,?TX+9@1150,?TX+:@1160");
    LogicNode_answer(&node, eventId("RX+5"));
    LogicNode_answer(&node, eventId("TX+4"));
    play("5000:APPR@4165");
    checkNumber("TX+4", stateOf(&node.consumed, "TX+4"), LOGIC_TRUE);
    checkNumber("TX+3", stateOf(&node.consumed, "TX+3"), LOGIC_FALSE);
    play("RX+5: RX+7: RX+5:APPR");

    newTest("A new Link is announced");
    boot();
    putEvent(settings.circuitReceived[7].link, eventId("RX"));
    LogicNode_settingsWritten(&node, now);
    LogicNode_settingsDone(&node);
    play("2000:+RX/8@1010");
    LogicNode_settingsWritten(&node, now);
    LogicNode_settingsDone(&node);
    play("3000:");
}

/* Test 19 of the spec: the mast, power lost with yellow standing. */
static void mastWithYellow(int atStartup)
{
    newTest("Startup");
    addMast();
    boot();
    play("Bclr:GRN Cocc:YEL");
    wait(5000);
    settings.atStartup = (uint8_t)atStartup;
    powerCut();
}

#define QUESTIONS "?Bclr@1010,?Bocc@1020,?Cclr@1030,?Cocc@1040"

static void testStartup(void)
{
    mastWithYellow(0);
    play("9000:");
    play("Cclr:GRN");

    mastWithYellow(1);
    play("2000:" QUESTIONS);
    checkNumber("asking", node.engine.phase, LOGIC_ASKING);
    LogicNode_answer(&node, eventId("Bclr"));
    LogicNode_answer(&node, eventId("Cocc"));
    play("9000:");
    checkNumber("running", node.engine.phase, LOGIC_RUNNING);
    checkNumber("YEL still stands", stateOf(&node.produced, "YEL"), LOGIC_TRUE);

    mastWithYellow(1);
    play("2000:" QUESTIONS);
    LogicNode_answer(&node, eventId("Bocc"));
    LogicNode_answer(&node, eventId("Cclr"));
    play("9000:RED@4045");
    LogicNode_answer(&node, eventId("Bclr"));       /* too late to count */
    play("9500: Bclr:GRN");

    mastWithYellow(2);
    play("9000:" QUESTIONS ",YEL@4045");

    mastWithYellow(1);
    settings.waitSeconds = 1;
    busHasRoom = false;                             /* the questions wait for room on the bus */
    play("3000:");
    busHasRoom = true;
    play("4000:?Bclr@3005,?Bocc@3015,?Cclr@3025,?Cocc@3035");
    LogicNode_answer(&node, eventId("Bocc"));
    play("9000:RED@4040");

    newTest("A new node asks and finds out");
    addMast();
    settings.atStartup = 1;
    boot();
    play("2000:" QUESTIONS);
    LogicNode_answer(&node, eventId("Bocc"));
    play("9000:RED@4045");
}

static void testSaving(void)
{
    newTest("When states are saved");
    ADD(.v1 = { "A", "a" }, SEND(NOW("X")));
    boot();
    pageWrites = 0;
    wait(20000);
    checkNumber("nothing changed", (unsigned long)pageWrites, 0);
    play("A:X 22995:");
    checkNumber("5 ms early", (unsigned long)pageWrites, 0);
    wait(23010);
    checkNumber("one record", (unsigned long)pageWrites, 2);
    wait(40000);
    checkNumber("and no more", (unsigned long)pageWrites, 2);

    pageWrites = 0;
    for (int i = 0; i < 20; i++) {                  /* a change every second, for 20 seconds */
        LogicNode_event(&node, eventId(i % 2 ? "A" : "a"));
        wait(now + 1000);
        if (i == 9) checkNumber("within 10 seconds", (unsigned long)pageWrites, 0);
        if (i == 10) checkNumber("after 10 seconds", (unsigned long)pageWrites, 2);
    }
    wait(now + 5000);
    checkNumber("twice in 20 seconds", (unsigned long)pageWrites, 4);

    newTest("A power cut while saving");
    ADD(.v1 = { "A", "a" }, SEND(NOW("X")));
    ADD(.v1 = { "B", "b" }, SEND(NOW("Y")));
    boot();
    const char *const event[] = { "A", "B", "a", "b" };
    for (int round = 0; round < 10; round++) {      /* all four places in turn, more than twice */
        LogicNode_event(&node, eventId(event[round % 4]));
        wait(now + 5000);
        const bool a = round % 4 < 2, b = round % 4 == 1 || round % 4 == 2;
        LogicNode_event(&node, eventId(a ? "a" : "A"));
        pagesUntilPowerCut = round % 2;             /* the next record is lost, or half written */
        wait(now + 5000);
        powerCut();
        checkNumber("A as it was before", stateOf(&node.consumed, "A"), a ? LOGIC_TRUE : round < 2 ? 99 : LOGIC_FALSE);
        checkNumber("B as it was before", stateOf(&node.consumed, "B"), b ? LOGIC_TRUE : round == 0 ? LOGIC_NONE : LOGIC_FALSE);
    }

    newTest("Sequence numbers wrap around");
    ADD(.v1 = { "A", "a" }, SEND(NOW("X")));
    boot();
    node.sequence = 0xFFFFFFFD;
    for (int round = 0; round < 7; round++) {
        LogicNode_event(&node, eventId(round % 2 ? "a" : "A"));
        wait(now + 5000);
        powerCut();
        checkNumber("the newest", stateOf(&node.consumed, "A"), round % 2 ? LOGIC_FALSE : LOGIC_TRUE);
    }

    newTest("A chip that does not write");
    ADD(.v1 = { "A", "a" }, SEND(NOW("X")));
    boot();
    chipWorks = false;
    play("A:X");
    wait(8000);
    checkNumber("failed twice", node.failedSaves, 2);
    chipWorks = true;
    wait(12000);
    powerCut();
    checkNumber("saved in the end", stateOf(&node.consumed, "A"), LOGIC_TRUE);
    checkNumber("counted since power-up", node.failedSaves, 0);

    newTest("A power cut before startup is done");
    addMast();
    boot();
    play("Bclr:GRN");
    wait(5000);
    settings.atStartup = 1;
    settings.waitSeconds = 20;
    powerCut();
    wait(2000);
    LogicNode_answer(&node, eventId("Bocc"));
    wait(15000);
    sentLength = 0;                     /* the questions */
    settings.waitSeconds = 3;
    powerCut();
    play("2000:" QUESTIONS);
    LogicNode_answer(&node, eventId("Bocc"));       /* so this must still count as a change */
    play("9000:RED@4045");
}

static unsigned long statusNumber(uint32_t offset, int count)
{
    uint8_t bytes[8];
    unsigned long number = 0;
    LogicNode_readStatus(&node, offset, bytes, (uint16_t)count);
    for (int i = 0; i < count; i++) number = number << 8 | bytes[i];
    return number;
}

static void testStatus(void)
{
    newTest("Status page");
    settings.atStartup = 1;
    ADD(.v1 = { "A", "a" }, .function = LOGIC_AND, .v2 = { "B", "b" }, .delay = 70, .units = LOGIC_SECONDS, SEND(LATER("X")));
    ADD(.v1 = { "P", "Q" }, SEND(NOW("Q")));
    ADD(.v1 = { "Q", "P" }, SEND(NOW("P")));
    LogicNode_init(&node, &settings, chip, 32, &hooks);
    checkNumber("starting", statusNumber(0, 1), 0);
    LogicNode_online(&node, now);
    LogicNode_run(&node, now);
    checkNumber("asking", statusNumber(0, 1), 1);
    wait(6000);
    checkNumber("running", statusNumber(0, 1), 2);
    checkNumber("in use", statusNumber(1, 1), 3);
    checkNumber("consumed", statusNumber(2, 2), 6);
    checkNumber("produced", statusNumber(4, 2), 3);
    checkNumber("not listed", statusNumber(6, 2), 0);
    checkNumber("clock hour", statusNumber(12, 1), 255);
    checkNumber("chip", statusNumber(15, 1), 32);
    checkNumber("V1, V2, value, outcome", statusNumber(32, 4), 0x02020002);
    LogicNode_event(&node, eventId("A"));
    LogicNode_event(&node, eventId("B"));
    LogicNode_run(&node, now);
    checkNumber("V1, V2, value, outcome", statusNumber(32, 4), 0x01010101);
    checkNumber("the last event", statusNumber(16, 4), 0x42000000);
    wait(now + 4000);
    checkNumber("delay left", statusNumber(36, 4), 66000);
    LogicNode_event(&node, eventId("P"));
    wait(now + 1000);
    checkNumber("the loop is named", statusNumber(10, 1) == 2 || statusNumber(10, 1) == 3, 1);
    checkNumber("the last conditional", statusNumber(LOGIC_STATUS_BYTES - 8, 4), 0x02020202);

    newTest("Settings that can't be used");
    addMast();
    LogicNode_init(&node, &settings, 0, 32, &hooks);
    LogicNode_online(&node, now);
    LogicNode_settingsWritten(&node, now);
    play("Bocc: 9000:");
    checkNumber("stopped", statusNumber(0, 1), 3);
    checkNumber("in use", statusNumber(1, 1), 0);
}

static void testLimits(void)
{
    newTest("More events than the library can list");
    static char name[64][8][5];
    for (int i = 0; i < 64; i++) {
        for (int e = 0; e < 8; e++) {
            name[i][e][0] = 'E';
            name[i][e][1] = (char)('0' + i / 8);
            name[i][e][2] = (char)('0' + i % 8);
            name[i][e][3] = (char)('0' + e);
        }
        ADD(.v1 = { name[i][0], name[i][1] }, .function = LOGIC_OR, .v2 = { name[i][2], name[i][3] },
            SEND(NOW(name[i][4]), NOW(name[i][5]), NOW(name[i][6]), NOW(name[i][7])));
    }
    boot();
    checkNumber("consumed", node.consumed.count, 255);
    checkNumber("produced", node.produced.count, 255);
    checkNumber("one of each did not fit", statusNumber(6, 2), 2);
    play("E772:E774,E775,E776,E777 E000:E004,E005,E006,E007");
}

int main(void)
{
    testDefaults();
    testMast();
    testGate();
    testSettings();
    testCircuits();
    testStartup();
    testSaving();
    testStatus();
    testLimits();

    printNumber((unsigned long)checks);
    print(" checks, ");
    printNumber((unsigned long)failures);
    print(" failed. The node uses ");
    printNumber((unsigned long)(sizeof node + sizeof settings));
    print(" bytes of memory.\n");
    return failures != 0;
}
