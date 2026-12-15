import copy,os,sys,time,json,queue,subprocess,threading
from datetime import datetime
from pathlib import Path
import core as c
import habits,source

HOME=Path(os.environ.get("LOCALAPPDATA",str(Path.home())))/"EchoNote4"
BUILTINS=(("todo","待办清单",c.TODO),("comic","日记漫画",c.COMIC),("daily","日常",c.CARD),("clock","月课表",c.CLOCK))
def save(path,data):
    tmp=path.with_suffix(".tmp")
    tmp.write_text(json.dumps(data,ensure_ascii=False,indent=2),encoding="utf8")
    tmp.replace(path)

class Engine:
    def __init__(self,home=HOME):
        self.home=home
        home.mkdir(exist_ok=True,parents=True)
        self.file=home/"settings.json"
        self.cfg=json.loads(self.file.read_text("utf8")) if self.file.exists() else habits.defaults()
        if not self.file.exists():save(self.file,self.cfg)
        self.screen=c.Screen(home/"state.json")
        self.screen.config=self.cfg
        self.data=(str(datetime.now(c.ZONE).date()),{},[],[],[])
        self.q=queue.Queue()
        self.busy=False
        self.proc=None
        self.device="仅预览"
        self.status="准备同步"
        self.due=0;self.todo_due=0
        self.version=0
        self.ready=self.pending=False
        self.sent=None
        self.apply()

    def apply(self,select=None):
        s=self.screen
        s.rotation=[tab for k,_,tab in BUILTINS if self.cfg[k]]
        s.rotation.extend(i+10 for i,r in enumerate(self.cfg["habits"]) if r["enabled"])
        s.config=self.cfg
        if not self.cfg["alerts"]:s.popup=None;s.alerts.clear()
        if select is not None or s.tab not in s.rotation:
            s.tab=0;s.pos=0;s.turn=-1;s.focus=s.action=None;s.pending_images=None
        else:s.turn=s.rotation.index(s.tab)
        self.recalculate()
        if select in s.rotation and s.items(select) and not s.popup:
            s.tab=select;s.turn=s.rotation.index(select);s.pos=0;s.part=0
            s.next_frame=time.monotonic()+s.page_seconds()

    def commit(self,select=None):
        save(self.file,self.cfg)
        self.version+=1
        self.apply(select)
        self.due=0

    def recalculate(self):
        now=datetime.now(c.ZONE)
        day,events,cards,pics,warnings=self.data
        if day!=str(now.date()):day,events,cards,pics=str(now.date()),{},[],[]
        rules=self.cfg["classes"]
        history={}
        if self.cfg["clock"]:
            for date,items in events.items():
                at=now if day==date else datetime.fromisoformat(date+"T23:59:59+08:00")
                history[date]=c.class_status(items,at,rules)
        s=self.screen
        s.custom={i+10:habits.render(rule,events,now) for i,rule in enumerate(self.cfg["habits"]) if rule["enabled"]}
        s.update((day,cards,pics,history.pop(day,{}),history))
        if not self.cfg["alerts"]:s.alerts.clear()

    def request(self,login=False):
        if self.busy:return
        self.busy=True
        cfg=copy.deepcopy(self.cfg)
        version=self.version
        full=login or time.monotonic()>=self.due
        if full:self.status="正在同步 Echo" if not login else "请在浏览器完成授权"
        def job():
            errors=[]
            try:
                if login:source.login()
                if not source.status()["logged_in"]:
                    errors.append("请登录 Echo")
                    return
                if cfg["alerts"] or cfg["todo"]:
                    try:self.q.put(("tasks",version,c.echo_tasks(full),full))
                    except Exception:errors.append("待办读取失败")
                if full:
                    data=source.read(datetime.now(c.ZONE),cfg)
                    self.q.put(("data",version,data))
                    if data[4]:errors.append("、".join(data[4])+"读取失败")
            except Exception:errors.append("请检查 Echo 授权或网络")
            finally:self.q.put(("done",version,full,errors,login))
        threading.Thread(target=job,daemon=True).start()

    def connect(self,target):
        if not habits.target_ok(target):raise ValueError("请输入 NOTE4 的 IPv4 地址或设备 ID")
        self.stop()
        exe=Path(__file__).with_name("bridge.exe")
        p=subprocess.Popen([str(exe),target],cwd=self.home,stdin=subprocess.PIPE,stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,creationflags=subprocess.CREATE_NO_WINDOW,text=True,encoding="utf8")
        self.proc=p;self.device="连接中";self.sent=None
        def read():
            for line in p.stdout:self.q.put(("device",p,line.strip()))
            self.q.put(("device",p,"end"))
        threading.Thread(target=read,daemon=True).start()

    def stop(self):
        p=self.proc
        self.proc=None;self.pending=self.ready=False
        self.device="仅预览"
        if p:
            try:p.stdin.close()
            except OSError:pass
            try:p.wait(2)
            except subprocess.TimeoutExpired:p.terminate();p.wait(3)
            p.stdout.close()

    def send(self,im):
        if not self.ready or self.pending or self.sent==im.tobytes():return
        try:
            im.save(self.home/"screen.png")
            self.proc.stdin.write("screen.png\n");self.proc.stdin.flush()
            self.pending=True;self.sent=im.tobytes()
        except OSError:self.stop();self.device="发送失败，请重连"

    def poll(self):
        s=self.screen;changed=False
        while not self.q.empty():
            msg=self.q.get();kind,ref=msg[:2]
            if kind=="device":
                if ref is not self.proc:continue
                key=msg[2]
                if key=="ready":self.ready=True;self.device="已连接"
                elif key=="shown":self.pending=False;self.device="已连接 · 16 级灰阶"
                elif key in ("Up","Down","LongUp","LongDown","Confirm"):s.key(key)
                elif key in ("end","paused"):self.stop();self.device="连接已断开，请检查设备占用"
                changed=True
            elif kind=="done":
                self.busy=False
                if self.version!=ref:continue
                self.todo_due=time.monotonic()+30
                if msg[2]:self.due=time.monotonic()+(60 if msg[3] else 300)
                if msg[3]:self.status=" · ".join(msg[3])
                elif msg[2]:self.status=datetime.now().strftime("%H:%M")+" 已同步"
                if msg[2]:
                    save(self.home/"status.json",dict(time=datetime.now().isoformat(timespec="seconds"),
                         status=self.status,task_pages=len(s.list_pages),comic_segments=len(s.images),
                         daily_pages=len(s.cards),classes=len(s.marked),habit_pages=len(s.custom)))
                changed=True
            elif ref==self.version:
                if kind=="tasks":s.sync_tasks(msg[2],msg[3])
                if kind=="data":self.data=msg[2];self.recalculate()
                changed=True
        if str(datetime.now(c.ZONE).date())!=s.day:
            s.images=[];s.pending_images=None;s.tab=0;s.turn=-1
            self.recalculate();self.due=0;changed=True
        if not self.busy and (time.monotonic()>=self.due or (self.cfg["alerts"] and time.monotonic()>=self.todo_due)):
            self.request();changed=True
        return s.tick() or changed
