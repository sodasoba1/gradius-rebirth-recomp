"""Condition-register liveness for recomp.py.

Every compare and every record form (Rc=1) stores a whole 4-bit CR field into Ctx::cr, but usually one
bit of it is read, often by the very next branch (which recomp.py already fuses with the compare). This
pass computes, for every instruction of a function, which CR bits can still be read afterwards, so the
generator stores only those. Ctx::cr stays the home of the CR: every bit that is live is stored as
before, so interrupts, context switches and mfcr see the right value of every bit anyone reads.

What is live where (the PowerPC EABI the game's compiler follows):
- return: only cr2-cr4, the callee-saved fields (a caller may read them after the call);
- call (bl, bctrl, blrl): everything live after it, plus cr1.eq (bit 6: the varargs FP flag the callee
  may test); the callee itself may clobber the volatile fields, which we do not need to know;
- any exit we cannot follow (tail jump, indirect jump, unknown or unimplemented instruction, sc, rfi,
  falling off the end): every bit.
mfcr, mcrf and the CR logical ops read what they read; mtcrf writes the fields of its mask.
"""

ALL = 0xFFFFFFFF
RET_LIVE = 0x00FFF000          # cr2, cr3, cr4
BIT6 = 1 << (31 - 6)           # cr1.eq


def fmask(fld):
    return 0xF << (28 - 4 * fld)


def bmask(bit):
    return 1 << (31 - bit)


# record-form (Rc=1) mnemonics that recomp.py writes cr0 for when f['rc'] is set
RC_OPS = {'add', 'subf', 'mullw', 'mulhw', 'mulhwu', 'divw', 'divwu', 'addc', 'adde', 'subfc', 'subfe',
          'neg', 'addze', 'addme', 'subfze', 'subfme',
          'and', 'or', 'xor', 'nor', 'nand', 'andc', 'orc', 'eqv', 'slw', 'srw', 'sraw',
          'srawi', 'extsb', 'extsh', 'cntlzw', 'rlwinm', 'rlwimi', 'rlwnm'}
CMP_OPS = {'cmp', 'cmpi', 'cmpl', 'cmpli', 'fcmpu', 'fcmpo', 'ps_cmpu0', 'ps_cmpo0', 'ps_cmpu1', 'ps_cmpo1'}
CR_LOGIC = {'crxor', 'cror', 'crand', 'crnor', 'crnand', 'creqv', 'crandc', 'crorc'}
NO_CR = {'sync', 'isync', 'eieio', 'dcbf', 'dcbst', 'dcbt', 'dcbtst', 'dcbi', 'icbi', 'tw', 'twi', 'tlbie',
         'tlbsync', 'mfsr', 'mtsr', 'dcbz', 'dcbz_l'}


def analyse(start, end, words, decode, labels, jt_targets, fused, inline_ok):
    """Returns {pc: live-out mask} for the function [start, end).

    words: pc -> instruction word; labels: in-function branch targets; jt_targets: switch targets of
    the function's bctr; fused: pcs of conditional branches whose condition recomp.py takes from the
    compare just before (they read no CR bit); inline_ok(t): True when a call to t is inlined as a
    register save/restore sequence (no CR effect)."""
    pcs = list(range(start, end, 4))
    gen, kill, succ, extra = {}, {}, {}, {}
    for pc in pcs:
        m, f = decode(words[pc])
        g = k = x = 0           # x: bits live after this instruction because of an exit
        nxt = [pc + 4] if pc + 4 < end else []
        s = nxt                 # successors inside the function
        falls = True            # may continue at pc + 4
        if m is None:
            g = ALL
        elif m == 'b':
            t = (f['li'] if f['aa'] else pc + f['li']) & 0xffffffff
            if f['lk']:
                if not inline_ok(t):
                    g |= BIT6           # call: everything live after it passes through (no kill)
            elif start <= t < end:
                s, falls = [t], False
            else:
                s, x, falls = [], ALL, False   # tail jump
        elif m in ('bc', 'bclr', 'bcctr'):
            bo, bi = f['bo'], f['bi']
            if m == 'bcctr':
                bo |= 4
            if not bo & 16 and pc not in fused:
                g |= bmask(bi)
            always = bool((bo & 16) and (bo & 4))
            if f['lk']:
                g |= BIT6               # (conditional) call
            elif m == 'bc':
                t = (f['bd'] if f['aa'] else pc + f['bd']) & 0xffffffff
                if start <= t < end:
                    s = [t] + ([] if always else nxt)
                else:
                    s, x = ([] if always else nxt), ALL
                falls = not always
            elif m == 'bclr':
                s, x, falls = ([] if always else nxt), RET_LIVE, not always
            else:   # bcctr
                s = sorted(jt_targets) + ([] if always else nxt)
                x, falls = ALL, not always   # dispatch when no case matches
        elif m in ('sc', 'mfcr'):
            g = ALL
        elif m == 'rfi':
            g, s, x, falls = ALL, [], ALL, False
        elif m in CMP_OPS:
            k = fmask(f['crf'])
        elif m in ('addic.', 'andi.', 'andis.', 'stwcx.'):
            k = fmask(0)
        elif m in RC_OPS and f.get('rc'):
            k = fmask(0)
        elif m in CR_LOGIC:
            k = bmask(f['crbd'])
            if not (f['crba'] == f['crbb'] and m in ('crxor', 'creqv', 'crandc', 'crorc')):   # those are constants
                g = bmask(f['crba']) | bmask(f['crbb'])
        elif m == 'mcrf':
            g, k = fmask(f['crfs']), fmask(f['crfd'])
        elif m == 'mtcrf':
            for i in range(8):
                if f['crm'] & (0x80 >> i):
                    k |= fmask(i)
        if falls and pc + 4 >= end:
            x = ALL                     # runs into the next function
        gen[pc], kill[pc], succ[pc], extra[pc] = g, k & ~g, s, x
    live_in = {pc: 0 for pc in pcs}
    live_out = {pc: 0 for pc in pcs}
    changed = True
    while changed:
        changed = False
        for pc in reversed(pcs):
            out = extra[pc]
            for t in succ[pc]:
                out |= live_in.get(t, ALL)
            inn = gen[pc] | (out & ~kill[pc])
            if out != live_out[pc] or inn != live_in[pc]:
                live_out[pc], live_in[pc] = out, inn
                changed = True
    return live_out
