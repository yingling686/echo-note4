from pathlib import Path
import tempfile,time,sys,copy
from datetime import datetime
import habits as h,core as c,engine,ui
sys.path.append(str(Path(__file__).resolve().parents[1]))
from test_bridge import Peer

now=datetime(2026,12,15,12,tzinfo=c.ZONE)
day=now.date()
def event(a,b,text="在公园跑步，跑完了"):
    return dict(title=text,summary="",start_time=f"{day}T{a}:00+08:00",end_time=f"{day}T{b}:00+08:00")
rule=dict(h.preset(0),terms="跑步、慢跑+公园",start="08:00",end="09:00",minutes=30)
h.validate(rule)
ev=[event("07:40","08:20"),event("08:15","08:30")]
def match(records,r=rule):return h.measure(r,day,records,now)
assert match(ev)==20
assert match(ev+ev,dict(rule,total=True))==30
assert match([event("08:45","09:35")])==15
assert match([event("09:00","10:00")])==0
for text in ["计划在公园跑步，预计跑完","公园跑步没跑完","公园跑步","跑步完成","明天在公园跑步完成"]:
    assert match([event("08:00","08:30",text)])==0
assert match(ev,dict(rule,days=[1])) is None
for r in [dict(rule,terms=""),dict(rule,finish=""),dict(rule,minutes=61),dict(rule,start="25:00")]:
    try:h.validate(r)
    except ValueError:pass
    else:raise AssertionError
for r in h.defaults()['habits']:h.validate(r)
slots=h.defaults()["classes"]
r=dict(slots[0],terms="数学+讲解",finish=["结束"],minimum=25,cross=36)
assert c.evidence(r,event("08:30","08:55","数学讲解结束"),now,[r])[0]=="已打卡"
assert c.evidence(r,event("08:30","08:54","数学讲解结束"),now,[r])[0]=="待确认"
with tempfile.TemporaryDirectory() as t:
    e=engine.Engine(Path(t));s=e.screen
    for k,_,_ in engine.BUILTINS:e.cfg[k]=False
    e.cfg["alerts"]=False;e.commit()
    s.sync_tasks({});s.sync_tasks({"a":[1,"测试提醒"]})
    assert not s.popup and not s.rotation and s.tab==0
    assert s.render().size==(400,300)
    for r in e.cfg["habits"]:r["enabled"]=True
    e.commit(10);assert s.tab==10
    u=ui.UI(e);u.update_idletasks()
    for i in range(3):
        d=ui.Editor(u,i);d.test()
        assert d.value()==e.cfg["habits"][i]
        d.destroy()
    d=ui.Editor(u,None)
    for key,val in [("name","测试"),("terms","练习"),("finish","完成")]:d.v[key].set(val)
    d.submit();assert s.tab==13 and len(e.cfg["habits"])==4
    def widgets(w):
        for node in w.winfo_children():
            yield node
            yield from widgets(node)
    for expected in (True,False):
        control=next(x for x in widgets(u.tabs[0]) if isinstance(x,ui.tk.Checkbutton) and x.cget('text')=='待办清单')
        control.invoke()
        assert e.cfg['todo']==expected
    d=ui.Editor(u,0,True);d.v["minutes"].set("23");d.submit()
    assert engine.Engine(Path(t)).cfg["classes"][0]["minimum"]==23
    assert s.rotation==[10,11,12,13]
    u.close()
    peer=Peer()
    try:
        e.due=e.todo_due=time.monotonic()+90
        e.connect("127.0.0.1:"+str(peer.sock.getsockname()[1]))
        def pump(until):
            deadline=time.monotonic()+10
            while time.monotonic()<deadline:
                e.poll();e.send(s.render())
                if until():return
                time.sleep(.04)
            raise AssertionError(e.device)
        pump(lambda:e.ready and not e.pending and peer.images)
        start=s.tab
        peer.key(3)
        pump(lambda:s.tab!=start and not e.pending)
        assert set(peer.formats)=={4}
    finally:
        e.stop();peer.close()
    print("PASS: thresholds, multi-keyword, exclusions, duplicate intervals, templates, switches, GUI persistence, bridge & buttons")
