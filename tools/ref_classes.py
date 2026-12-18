"""ref_classes.py - what may differ between the program and the recorded logs of the original, each with its reason and a rule the
comparison with those logs checks (a development tool; the logs are not part of this source). Anything that no rule explains is a failure. Holds no game data.

Adding a class is a decision: give the reason, the evidence, and a rule narrow enough that a fault cannot hide in it
(the comparison's control plants differences beside each rule; they must still fail)."""

# `session`, a free run at the original's pace, leaves out one range and knows no other class: the stack below the main loop, where the original has
# interrupt frames and the program's own calls leave nothing.
STACK = "1F00-1FFF"

# `step`, pace = fast: bytes the end of a tick does not define; never compared and never taken from the log. first, last, why
LEAVE = [
    (0x1F00, 0x1FFF, "the dead stack below the main loop: interrupt frames and calls that are over; the program keeps no stack there"),
    (0x000E, 0x000E, "the interrupt's own work byte"),
    (0x0060, 0x0065, "the interrupt's line counter and work bytes: the program calls its band routines by itself"),
    (0x00A2, 0x00AF, "scroll values as last copied for the picture unit: the console copies them in the middle of the logic when a tick takes "
                     "several frames; the scroll itself ($056E-$05B2) is compared"),
    (0x00BC, 0x00BF, "the interrupt's work bytes"),
    (0x0446, 0x044A, "the interrupt's work bytes"),
    (0x0C80, 0x0CA7, "the queue of uploads: emptied by the interrupt, what is left in it has no meaning"),
]


def counter(t):
    """The frame counter $08: the program spends one frame on a tick where the console took several. The log must be ahead by exactly the
    frames it took more (nothing at the first tick: the interrupt is not on yet while the console starts). A slow tick where it is NOT
    ahead is a fault as well: said as a negative address."""
    if t.k == 1 or t.frames == 1: return
    return {8, 9} if (t.log(8) | t.log(9) << 8) - (t.ours(8) | t.ours(9) << 8) & 0xFFFF == t.frames - 1 else {-8}


UPLOAD = """$0120 and $0121, "an upload is waiting": set by the logic, cleared by the frame interrupt when it has done it. The log is cut where the
logic goes on, the program after its frame handler: the flag may still stand on one side. It does so in 84 of the 206,934 ticks of the 13
routes and 21 of the 80,600 of a second set of 14 recordings; these are named, with both values, in a list kept with the recordings. Any other is a failure."""


LATE_PADS = """The console read the pads again in the middle of a tick of several frames (the log has one pad line a tick). Proof by trying
it: the same tick from the same state, the fighters finding the pads the route
pressed in one of the tick's later frames, must come out equal in every byte."""

IRQ_BYTES = (0x08, 0x0E)                     # bytes the frame interrupt raises by one: the frame counter and its own work byte


IRQ_COPY = """On the console the frame interrupt may run in the middle of a tick of several frames, in `step` only after the logic. A byte the logic
made from one of the interrupt's bytes after that point holds, in the program, that byte's value as the tick began, and in the log the value
one higher. a_01 and a_03, tick 3023 (found by watching both runs): a left-over particle whose piece list
(92:FF94) runs into the mirror of work RAM copies $08 & $CF into $0A57 and $0E into $0A59. Listed with the development recordings by route, tick,
address, both values, the interrupt's byte and the mask the logic applied; each line must meet irq_line() against the log, and a listed line
the run does not meet is a failure. `session`, at the original's pace, must hold the same bytes."""


def irq_line(ours, theirs, v, mask):
    """IRQ_COPY's rule for one listed byte: v is the interrupt's byte as the tick began (from the log); the program holds v & mask, the log
    (v + 1) & mask, and they differ."""
    return ours == v & mask and theirs == (v + 1) & 0xFF & mask and ours != theirs


STEP = [counter]                           # judged on what differs; UPLOAD by its list, LATE_PADS by a second run

# Two routes that between them find most faults: for a look in between.
QUICK = ["story_win", "duel_2p_win"]

# The picture's memories are filled by programs that run at a line of the frame (as worked out from the original: the numbers over the fighters at line
# 110, sprites, colours and the rest at 216). Logic that ended after that line is seen a tick later in the original; our program runs them after
# the logic. Proof at each place: the original's sum is the one our memory had a tick earlier, and the log says that the logic ended so late.
BAND = {"t": 110, "c": 216, "s": 216}

# Places (every 64 ticks) where the tile memory (t), the colours (c) or the sprite list (s) are not the original's in `step`; in 1.2 as well. A place
# may leave this list, never enter it. The first three come from the way `step` works, not from the game (`session` has them all equal):
# - story_password_loss 6848: the log is cut while the original's upload still waits ($0120 = FF there, 00 here: upload_flags.txt).
# - cov_story_next 14784 and 14848: in ticks 14781 and 14790 ours still waits ($0120 = FF here, 00 there); `step` then takes the log's work RAM, the
#   flag goes to 00, and the upload is never made here: 768 bytes from $D000 stay the old ones until the game sends others.
# attract_long (a log beside the 13 routes) is OPEN: not looked into.
OPEN_MEMORY = {
    "story_password_loss.port": {6848: "t"},
    "cov_story_next.port": {14784: "t", 14848: "t"},
    "attract_long.port": {6848: "t", **dict.fromkeys(range(11200, 33281, 64), "t"), 21120: "tcs"},
}

# Sound commands that stood for less than a frame, so that the original's sound program, which asks once a pass, never read them: (tick, channel,
# value), set and taken back in the same or the next tick. Another one, or one of these missing, is a failure.
SHORT_COMMANDS = {"attract": [(5793, 0, 131)],
                  "team_battle": [(7702, 1, 11), (7702, 2, 12), (11961, 1, 0)],
                  "cov_free": [(1180, 3, 0)],
                  "cov_menus_next": [(4039, 3, 0), (9967, 2, 7), (9967, 3, 2)],
                  "cov_story_next": [(15155, 3, 0), (17373, 3, 1), (21322, 3, 1), (22657, 3, 1), (24729, 3, 1)],
                  "cov_duel_next": [(19035, 3, 0), (23288, 1, 21), (23288, 3, 21)],
                  "cov_team_next": [(7702, 1, 11), (7702, 2, 12), (11961, 1, 0)]}
