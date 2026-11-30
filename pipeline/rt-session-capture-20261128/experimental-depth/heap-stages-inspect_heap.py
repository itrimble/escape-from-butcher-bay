import lldb
def inspect(debugger,command,result,internal_dict):
 target=debugger.GetSelectedTarget(); p=target.GetProcess(); base=0x300000000; head=0x74000180; err=lldb.SBError()
 print("BASE",hex(base),"HEAD",hex(head))
 nxt=p.ReadUnsignedFromMemory(base+head,4,err); prev=p.ReadUnsignedFromMemory(base+head+4,4,err); print("HEAD_LINKS",hex(nxt),hex(prev),"ok",err.Success())
 node=nxt; seen=set()
 for i in range(128):
  if node==head: print("SENTINEL",i); break
  if node in seen: print("CYCLE",hex(node),i); break
  if node==0: print("NULL_NODE",i); break
  seen.add(node); e=lldb.SBError(); n=p.ReadUnsignedFromMemory(base+node,4,e); pr=p.ReadUnsignedFromMemory(base+node+4,4,e); size=p.ReadUnsignedFromMemory(base+((node-8)&0xffffffff),2,e)
  if i<12: print("NODE",i,hex(node),"next",hex(n),"prev",hex(pr),"size",hex(size),"ok",e.Success())
  if not e.Success(): break
  node=n
 for t in p:
  for f in t:
   if "sub_004218E0" in (f.GetFunctionName() or ""):
    print("HEAP_THREAD",t.GetThreadID(),"PC",hex(f.GetPC()),"X21",hex(f.FindRegister("x21").GetValueAsUnsigned()),"X24",hex(f.FindRegister("x24").GetValueAsUnsigned())); return
def __lldb_init_module(debugger,internal_dict):
 debugger.HandleCommand("command script add -f inspect_heap.inspect inspect_heap")
