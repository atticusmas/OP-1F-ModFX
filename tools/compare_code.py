import re, subprocess, sys
# compare_code.py <objdump> <OP-XY module.elf> <OP-1 Field pack elf> <namespace>: the effect's own functions, instruction by
# instruction, addresses of data and calls named by what they point at.
OBJDUMP = sys.argv[1]
def functions(elf):
    text = subprocess.run([OBJDUMP, "-d", "--no-show-raw-insn", "-C", elf], capture_output=True, text=True, check=True).stdout
    funcs, name, body, start = {}, None, [], 0
    for line in text.splitlines():
        m = re.match(r"^([0-9a-f]+) <(.+)>:$", line)
        if m:
            if name: funcs[name] = (start, body)
            name, body, start = m.group(2), [], int(m.group(1), 16)
            continue
        m = re.match(r"^([0-9a-f]+):\t(.*)$", line)
        if not (m and name): continue
        ins, _, comment = m.group(2).partition("/*")
        ins = ins.strip()
        target = re.search(r"<([^>]+)>", comment)
        if re.search(r"\.[LH] = 0x", ins) and target:            # half of an address: name what it points at
            sym = re.sub(r"\+0x[0-9a-f]+$", "", target.group(1))
            ins = re.sub(r"0x[0-9a-f]+", "<%s>" % sym, ins)
        elif re.search(r"\.H = 0x8[cd][0-9a-f]{2};", ins):           # the high half of an address in either image
            ins = re.sub(r"0x8[cd][0-9a-f]{2}", "<address>", ins)
        elif re.search(r"\.L = 0x[0-9a-f]+;", ins) and "=0x8" in comment:   # its low half, the register shown at 0x8...
            ins = re.sub(r"0x[0-9a-f]+", "<address>", ins)
        def rel(k):
            v = int(k.group(1), 16)
            return "+%d" % (v - start) if v >= 0x80000000 else k.group(0)
        ins = re.sub(r"0x([0-9a-f]{8})", rel, ins)
        ins = re.sub(r"\+-?\d+ <([^>+]+)>", lambda k: "<%s>" % k.group(1) if k.group(1) != name else k.group(0), ins)   # a call elsewhere: by name
        body.append(ins)
    if name: funcs[name] = (start, body)
    return funcs
a, b = functions(sys.argv[2]), functions(sys.argv[3])
NS = sys.argv[4]
def engine(n): return n.startswith(NS + "::")
same = diff = 0
for n in sorted(x for x in a if engine(x)):
    key = re.sub(r"\.constprop\.\d+|\.isra\.\d+|\.part\.\d+", "", n)
    match = [m for m in b if re.sub(r"\.constprop\.\d+|\.isra\.\d+|\.part\.\d+", "", m) == key]
    if not match: print("only in the OP-XY build:", n); continue
    A = a[n][1]; B = b[match[0]][1]
    norm = lambda body: [re.sub(r"\.constprop\.\d+|\.isra\.\d+|\.part\.\d+", "", i) for i in body]
    if norm(A) == norm(B): same += 1; print("same      %4d instructions  %s" % (len(A), key[:110]))
    else:
        diff += 1; print("DIFFERENT %4d / %4d  %s" % (len(A), len(B), key[:110]))
        for i,(x,y) in enumerate(zip(norm(A),norm(B))):
            if x!=y: print("   first difference at %d: %r vs %r" % (i,x,y)); break
for n in sorted(x for x in b if engine(x)):
    key = re.sub(r"\.constprop\.\d+|\.isra\.\d+|\.part\.\d+", "", n)
    if not any(re.sub(r"\.constprop\.\d+|\.isra\.\d+|\.part\.\d+", "", m) == key for m in a): print("only in the OP-1 Field build:", n)
print("same:", same, "different:", diff)
