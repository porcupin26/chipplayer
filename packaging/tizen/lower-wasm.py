# lower-wasm.py in.wat out.wat data code.js
# Makes a threaded module fit for Chromium 69, which has threads but neither bulk memory nor the wait and notify
# instructions. Copies become loops, waiting goes through JavaScript, and the data moves to a file of its own: for each
# piece the address, the size and the bytes. load.js puts them into the memory.
import re
import struct
import sys
src=open(sys.argv[1],encoding='latin1').read()
out=[];data={}
# data segments, one per line in wasm-dis output
def unesc(s):
    b=bytearray();i=0
    while i<len(s):
        c=s[i]
        if c!='\\': b.append(ord(c)); i+=1; continue
        n=s[i+1]
        if n in 'tnr"\'\\': b.append({'t':9,'n':10,'r':13,'"':34,"'":39,'\\':92}[n]); i+=2
        else: b.append(int(s[i+1:i+3],16)); i+=3
    return bytes(b)
lines=src.split('\n'); body=[]
for l in lines:
    m=re.match(r'^ \(data (\$\S+) (?:\(i32\.const (\d+)\) )?"(.*)"\)$',l)
    if m: data[m[1]]=(int(m[2]) if m[2] else None,unesc(m[3])); continue
    if l.startswith(' (data'): sys.exit('data: '+l[:80])
    body.append(l)
s='\n'.join(body)
where={}
for m in re.finditer(r'\(memory\.init (\$\S+)\s+\(i32\.const (\d+)\)\s+\(i32\.const (\d+)\)\s+\(i32\.const (\d+)\)',s): where[m[1]]=(int(m[2]),int(m[3]),int(m[4]))
print(len(data),'segments')
s=re.sub(r'\(memory\.init \$\S+','(call $lower_nothing',s); s=re.sub(r'\(data\.drop \$\S+\)','(nop)',s)
n=(s.count('(memory.copy'),s.count('(memory.fill'),s.count('(atomic.fence)')); s=s.replace('(memory.copy','(call $lower_copy').replace('(memory.fill','(call $lower_fill').replace('(atomic.fence)','(nop)'); print('copies, fills, fences',n)
print('waits, wakes',s.count('(memory.atomic.wait32'),s.count('(memory.atomic.notify'))
if re.search(r'memory\.atomic\.(wait32|notify) offset',s): sys.exit('an offset in a wait')
s=s.replace('(memory.atomic.wait32','(call $lower_wait').replace('(memory.atomic.notify','(call $lower_wake')
i=s.index(' (import '); s=s[:i]+' (import "lower" "wait" (func $lower_wait_js (param i32 i32 f64) (result i32)))\n (import "lower" "wake" (func $lower_wake (param i32 i32) (result i32)))\n'+s[i:]
funcs='''
 (func $lower_wait (param $a i32) (param $v i32) (param $t i64) (result i32) (call $lower_wait_js (local.get $a) (local.get $v) (f64.convert_i64_s (local.get $t))))
 (func $lower_nothing (param i32 i32 i32))
 (func $lower_fill (param $d i32) (param $v i32) (param $n i32) (local $w i64)
  (local.set $w (i64.mul (i64.extend_i32_u (i32.and (local.get $v) (i32.const 255))) (i64.const 72340172838076673)))
  (block $a (loop $l (br_if $a (i32.lt_u (local.get $n) (i32.const 8))) (i64.store align=1 (local.get $d) (local.get $w)) (local.set $d (i32.add (local.get $d) (i32.const 8))) (local.set $n (i32.sub (local.get $n) (i32.const 8))) (br $l)))
  (block $b (loop $m (br_if $b (i32.eqz (local.get $n))) (i32.store8 (local.get $d) (local.get $v)) (local.set $d (i32.add (local.get $d) (i32.const 1))) (local.set $n (i32.sub (local.get $n) (i32.const 1))) (br $m))))
 (func $lower_copy (param $d i32) (param $s i32) (param $n i32)
  (if (i32.le_u (i32.sub (local.get $d) (local.get $s)) (i32.sub (local.get $n) (i32.const 1))) (then
   (if (i32.eqz (local.get $n)) (then (return)))
   (block $a (loop $l (br_if $a (i32.lt_u (local.get $n) (i32.const 8))) (local.set $n (i32.sub (local.get $n) (i32.const 8))) (i64.store align=1 (i32.add (local.get $d) (local.get $n)) (i64.load align=1 (i32.add (local.get $s) (local.get $n)))) (br $l)))
   (block $b (loop $m (br_if $b (i32.eqz (local.get $n))) (local.set $n (i32.sub (local.get $n) (i32.const 1))) (i32.store8 (i32.add (local.get $d) (local.get $n)) (i32.load8_u (i32.add (local.get $s) (local.get $n)))) (br $m)))
   (return)))
  (block $c (loop $o (br_if $c (i32.lt_u (local.get $n) (i32.const 8))) (i64.store align=1 (local.get $d) (i64.load align=1 (local.get $s))) (local.set $d (i32.add (local.get $d) (i32.const 8))) (local.set $s (i32.add (local.get $s) (i32.const 8))) (local.set $n (i32.sub (local.get $n) (i32.const 8))) (br $o)))
  (block $e (loop $p (br_if $e (i32.eqz (local.get $n))) (i32.store8 (local.get $d) (i32.load8_u (local.get $s))) (local.set $d (i32.add (local.get $d) (i32.const 1))) (local.set $s (i32.add (local.get $s) (i32.const 1))) (local.set $n (i32.sub (local.get $n) (i32.const 1))) (br $p))))
'''
i=s.rindex(')'); s=s[:i]+funcs+')\n'
open(sys.argv[2],'w',encoding='latin1').write(s)
with open(sys.argv[3],'wb') as f:
    for k,(a,b) in data.items():
        if k in where: d,o,z=where[k]; b=b[o:o+z]
        elif a is not None: d=a
        else: print('unplaced',k,len(b)); continue
        f.write(struct.pack('<II',d,len(b))+b)

# The JavaScript half of waiting
js=open(sys.argv[4]).read()
hook='a: wasmImports'
if js.count(hook)!=1: sys.exit('imports not found')
js=js.replace(hook,"""a: wasmImports, lower: {
          wait: function(at, value, ns) { var r = Atomics.wait(new Int32Array(wasmMemory.buffer), at >>> 2, value, ns < 0 ? Infinity : ns / 1e6); return r === "ok" ? 0 : r === "not-equal" ? 1 : 2; },
          wake: function(at, count) { return Atomics.wake(new Int32Array(wasmMemory.buffer), at >>> 2, count < 0 ? Infinity : count); }
        }""")
open(sys.argv[4],'w').write("if (typeof Atomics !== 'undefined' && !Atomics.wake) Atomics.wake = Atomics.notify;\nif (typeof Atomics !== 'undefined' && !Atomics.notify) Atomics.notify = Atomics.wake;\n"+js)
