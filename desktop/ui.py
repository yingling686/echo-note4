import tkinter as tk
from tkinter import ttk,messagebox
from PIL import ImageTk
from engine import Engine,BUILTINS,HOME
import habits as h,core as c
import copy,os,sys,time,ctypes,traceback,tempfile
from datetime import datetime
from pathlib import Path

INK="#19332f";ACC="#106f60";MUTED="#516962";BG="#f0f4f2";WHITE="white";SOFT="#e1f0e9"
FONT="Microsoft YaHei UI"

def frame(parent,color=WHITE,**opts):return tk.Frame(parent,bg=color,**opts)
def label(p,text="",size=10,color=INK,bold=False,**kw):
    return tk.Label(p,text=text,font=(FONT,size,"bold" if bold else "normal"),fg=color,bg=p["bg"],anchor="w",**kw)
def button(p,text,cmd,primary=False):
    return tk.Button(p,text=text,command=cmd,bg=ACC if primary else BG,fg=WHITE if primary else INK,
        activebackground=SOFT,activeforeground=INK,relief="flat",bd=0,padx=11,pady=6,cursor="hand2",font=(FONT,10))
def check(p,text,var,cmd=None):
    return tk.Checkbutton(p,text=text,variable=var,command=cmd,bg=p["bg"],activebackground=p["bg"],
            selectcolor=WHITE,fg=INK,font=(FONT,10),cursor="hand2",anchor="w",bd=0)
def entry(p,var,width=12):
    return ttk.Entry(p,textvariable=var,font=(FONT,10),width=width)
def row(p,pady=4):
    f=frame(p,p["bg"]);f.pack(fill="x",pady=pady);return f
def field(p,name,var,width=34):
    f=row(p);label(f,name,width=11).pack(side="left")
    entry(f,var,width).pack(side="left",fill="x",expand=True)
def error(parent,text):messagebox.showerror("请检查设置",str(text),parent=parent)

class Editor(tk.Toplevel):
    def __init__(self,ui,index,course=False):
        super().__init__(ui)
        self.u=ui;self.i=index;self.course=course
        self.title("编辑课时" if course else ("新建打卡页" if index is None else "编辑打卡页"))
        self.transient(ui);self.resizable(False,False);self.configure(bg=WHITE)
        box=frame(self,padx=22,pady=15);box.pack(fill="both")
        cfg=ui.e.cfg
        if course:
            item=cfg["classes"][index]
            rule=dict(item,start=item["time"][0],end=item["time"][1],minutes=item.get("minimum",20),
                finish="、".join(item.get("finish",[])),cross=item.get("cross",36))
        elif index is None:rule=dict(h.preset(0),enabled=True,name="新打卡页",terms="",finish="完成、结束")
        else:rule=cfg["habits"][index]
        self.v={key:tk.StringVar(self,str(rule.get(key,""))) for key in
                ("name","template","terms","finish","exclude","start","end","minutes","cross")}
        self.on=tk.BooleanVar(self,rule.get("enabled",True));self.total=tk.BooleanVar(self,rule.get("total",False))
        self.days=[tk.BooleanVar(self,i in rule["days"]) for i in range(1,8)]
        f=row(box);label(f,self.title() if not course else rule["name"],15,INK,True).pack(side="left")
        if not course:
            check(f,"加入轮播",self.on).pack(side="right")
            field(box,"页面名称",self.v["name"])
            f=row(box);label(f,"打卡模板",width=11).pack(side="left")
            ttk.Combobox(f,values=h.TEMPLATES,state="readonly",font=(FONT,10),textvariable=self.v["template"]).pack(side="left",fill="x",expand=True)
        f=row(box);label(f,"重复星期",width=11).pack(side="left")
        for d,v in zip(h.DAYS,self.days):check(f,d,v).pack(side="left",padx=1)
        f=row(box);label(f,"有效时段",width=11).pack(side="left")
        entry(f,self.v["start"],8).pack(side="left");label(f," 至 ").pack(side="left")
        entry(f,self.v["end"],8).pack(side="left")
        label(f,"  同一天内",9,MUTED).pack(side="left")
        f=row(box);label(f,"最低分钟数",width=11).pack(side="left")
        entry(f,self.v["minutes"],7).pack(side="left")
        if course:
            label(f,"  跨节最低分钟  ").pack(side="left");entry(f,self.v["cross"],6).pack(side="left")
        else:check(f,"当天累计，重叠分钟只算一次",self.total).pack(side="left",padx=7)
        field(box,"活动关键词",self.v["terms"])
        field(box,"明确完成词",self.v["finish"])
        if not course:field(box,"排除词",self.v["exclude"])
        hint="同组用顿号分隔，命中任一即可。用 + 要求每组都命中。\n"
        hint+=("留空沿用原课程判断。填写后替换对应的识别条件。\n例如  感统、个训 + 拍球、跳绳 + 指导、带领" if course else
               "例如  跑步、慢跑 + 公园。活动词和完成词须在同一条记录中。\n未选累计时按最长单次计算，计划、否定语句会被排除。")
        label(box,hint,9,MUTED,justify="left").pack(anchor="w",pady=8)
        if not course:
            self.trial=label(box,"",10,ACC);self.trial.pack(anchor="w")
        f=row(box)
        button(f,"保存并应用",self.submit,True).pack(side="right")
        button(f,"取消",self.destroy).pack(side="right",padx=9)
        if not course:button(f,"试算今天",self.test).pack(side="left")
        self.update_idletasks()
        self.geometry("+%s+%s"%(max(0,ui.winfo_rootx()+(ui.winfo_width()-self.winfo_width())//2),
                                max(0,ui.winfo_rooty()+(ui.winfo_height()-self.winfo_height())//2)))
        self.grab_set()
    def value(self):
        r={k:v.get().strip() for k,v in self.v.items()}
        days=[i for i,v in enumerate(self.days,1) if v.get()]
        if not days:raise ValueError("请选择重复星期")
        if not r["minutes"].isdigit():raise ValueError("请输入整数分钟数")
        m=int(r["minutes"])
        if self.course:
            span=h.clock(r["end"])-h.clock(r["start"])
            if not r["cross"].isdigit() or not 1<=m<=int(r["cross"])<=span:
                raise ValueError("请确保 1 ≤ 最低分钟 ≤ 跨节最低分钟 ≤ 时段长度")
            if r["terms"] and not all(h.words(g) for g in r["terms"].split("+")):raise ValueError("活动词组不能为空")
            return dict(name=r["name"],time=[r["start"],r["end"]],days=days,minimum=m,cross=int(r["cross"]),
                        terms=r["terms"],finish=h.words(r["finish"]))
        r.pop("cross")
        r.update(days=days,enabled=self.on.get(),total=self.total.get(),minutes=m)
        h.validate(r)
        return r
    def test(self):
        try:r=self.value()
        except ValueError as exc:return error(self,exc)
        now=datetime.now(c.ZONE);events=self.u.e.data[1];day=now.date()
        m=h.measure(r,day,events.get(str(day),[]),now)
        result="今天未安排" if m is None else ("今天还未同步" if str(day) not in events else f"今天符合 {m} 分钟，目标 {r['minutes']} 分钟，"+("已达标" if m>=r["minutes"] else "未达标"))
        self.trial.config(text=result)
    def submit(self):
        try:
            r=self.value()
            cfg=self.u.e.cfg
            rows=cfg["classes" if self.course else "habits"]
            if self.course:
                for i,other in enumerate(rows):
                    if i!=self.i and set(r["days"])&set(other["days"]) and max(r["time"][0],other["time"][0])<min(r["time"][1],other["time"][1]):
                        raise ValueError("时段与"+other["name"]+"重叠")
            elif any(a["name"]==r["name"] for i,a in enumerate(rows) if i!=self.i):raise ValueError("请换一个页面名称")
            if self.i is None:self.i=len(rows);rows.append(r)
            else:rows[self.i]=r
            self.u.save(c.CLOCK if self.course else 10+self.i)
            self.destroy()
        except (ValueError,OSError) as exc:error(self,exc)

class UI(tk.Tk):
    def __init__(self,engine):
        super().__init__()
        self.e=engine
        self.title("Echo  ·  NOTE4 控制台")
        self.configure(bg=BG)
        self.tk.call("tk","scaling",4/3)
        self.geometry("1040x674");self.minsize(990,625)
        self.protocol("WM_DELETE_WINDOW",self.close)
        style=ttk.Style(self);style.theme_use("clam")
        style.configure("TNotebook",background=BG,borderwidth=0)
        style.configure("TNotebook.Tab",padding=(17,9),font=(FONT,10),background=BG,foreground=MUTED)
        style.map("TNotebook.Tab",background=[("selected",WHITE)],foreground=[("selected",ACC)])
        style.configure("TEntry",padding=5);style.configure("TCombobox",padding=5)
        top=frame(self,INK,padx=23,pady=13);top.pack(fill="x")
        label(top,"Echo   /   NOTE4",16,WHITE,True).pack(side="left")
        label(top,"   电脑控制台",11,"#b4dace").pack(side="left")
        self.status=label(top,"",10,WHITE);self.status.pack(side="right")
        main=frame(self,BG,padx=18,pady=15);main.pack(fill="both",expand=True)
        left=frame(main,WHITE,padx=14,pady=11);left.pack(side="left",fill="y")
        f=row(left);label(f,"屏幕预览",12,INK,True).pack(side="left")
        self.device=label(f,"",9,ACC);self.device.pack(side="right")
        self.display=tk.Label(left,bd=0,highlightthickness=1,highlightbackground="#c3d4ce");self.display.pack(pady=6)
        f=row(left)
        for text,key in [("长按 ↑","LongUp"),("↑","Up"),("确认","Confirm"),("↓","Down"),("长按 ↓","LongDown")]:
            button(f,text,lambda k=key:self.key(k)).pack(side="left",padx=2,expand=True,fill="x")
        f=row(left,9);self.target=tk.StringVar(self,self.e.cfg["target"])
        label(f,"设备地址  ").pack(side="left")
        self.ip=entry(f,self.target,17);self.ip.pack(side="left",fill="x",expand=True)
        self.start=button(f,"连接设备",self.connect,True);self.start.pack(side="right",padx=(8,0))
        label(left,"一台 NOTE4 只能连接一个服务。连接前请先暂停 NAS 版。",9,MUTED).pack(anchor="w")
        f=row(left,10)
        self.sync=button(f,"立即同步",self.refresh);self.sync.pack(side="left")
        self.login=button(f,"登录 Echo",lambda:self.e.request(True));self.login.pack(side="left",padx=8)
        button(f,"设置目录",lambda:os.startfile(self.e.home)).pack(side="right")
        book=ttk.Notebook(main);book.pack(side="left",fill="both",expand=True,padx=(14,0))
        self.tabs=[]
        for name in ("版面开关","打卡页","课时设置"):
            box=frame(book,padx=15,pady=11);book.add(box,text=name);self.tabs.append(box)
        self.build()
        self.paint()
        self.after(100,self.poll)

    def listing(self,box):
        canvas=tk.Canvas(box,bg=WHITE,highlightthickness=0,width=445,height=250)
        scrollbar=ttk.Scrollbar(box,orient="vertical",command=canvas.yview)
        canvas.configure(yscrollcommand=scrollbar.set)
        scrollbar.pack(side="right",fill="y");canvas.pack(side="left",fill="both",expand=True)
        inside=frame(canvas)
        win=canvas.create_window((0,0),window=inside,anchor="nw")
        inside.bind("<Configure>",lambda e:canvas.configure(scrollregion=canvas.bbox("all")))
        canvas.bind("<Configure>",lambda e:canvas.itemconfigure(win,width=e.width))
        def wheel(e):
            if inside.winfo_height()>canvas.winfo_height():canvas.yview_scroll(-int(e.delta/120),"units")
        for child in [canvas,inside]:child.bind("<MouseWheel>",wheel)
        inside.wheel=wheel
        return inside

    def build(self):
        for tab in self.tabs:
            for child in tab.winfo_children():child.destroy()
        self.vars=[]
        def toggle(p,title,obj,k,tab):
            v=tk.BooleanVar(self,obj[k]);self.vars.append(v)
            def change():
                obj[k]=v.get()
                self.save(tab if v.get() else 0)
            check(p,title,v,change).pack(side="left")
        box=self.tabs[0]
        label(box,"轮播与提醒",13,INK,True).pack(anchor="w")
        label(box,"勾选后立即保存。空版面自动跳过，每页停留 2 分钟。",9,MUTED).pack(anchor="w",pady=(4,10))
        areas=self.listing(box)
        for k,title,tab in (*BUILTINS,("alerts","新待办弹窗",None)):
            f=row(areas,6);toggle(f,title,self.e.cfg,k,tab)
            if tab:button(f,"查看",lambda t=tab:self.show(t)).pack(side="right")
            else:label(f,"仅提醒，12 秒后关闭",9,MUTED).pack(side="right")
        label(areas,"自定义打卡页",11,INK,True).pack(anchor="w",pady=(14,4))
        for i,r in enumerate(self.e.cfg["habits"]):
            f=row(areas,4);toggle(f,r["name"],r,"enabled",10+i)
            button(f,"查看",lambda t=10+i:self.show(t)).pack(side="right")
            label(f,r["template"]+"   ",9,MUTED).pack(side="right")
        box=self.tabs[1];f=row(box)
        label(f,"我的打卡页",13,INK,True).pack(side="left")
        button(f,"＋ 新建打卡页",lambda:Editor(self,None),True).pack(side="right")
        label(box,"同一套规则可选今日进度、本周统计或月历打卡。",9,MUTED).pack(anchor="w",pady=(0,10))
        habits=self.listing(box)
        if not self.e.cfg["habits"]:label(habits,"新建一张打卡页开始设置。").pack()
        for i,r in enumerate(self.e.cfg["habits"]):
            panel=frame(habits,BG,padx=12,pady=9);panel.pack(fill="x",pady=5)
            f=row(panel,1);toggle(f,r["name"],r,"enabled",10+i)
            label(f,r["template"],10,ACC).pack(side="right")
            days="".join(h.DAYS[x-1] for x in r["days"])
            label(panel,f"{r['start']} – {r['end']}    {'累计' if r['total'] else '单次'} {r['minutes']} 分钟    周{days}",9,MUTED).pack(anchor="w",pady=4)
            f=row(panel,1)
            button(f,"编辑规则",lambda j=i:Editor(self,j),True).pack(side="left")
            button(f,"预览",lambda j=i:self.preview(j)).pack(side="left",padx=6)
            button(f,"删除",lambda j=i:self.remove(j)).pack(side="right")
        box=self.tabs[2]
        label(box,"月课表",13,INK,True).pack(anchor="w")
        label(box,"每节课可单独调整星期、起止时间、最低时长和关键词。",9,MUTED).pack(anchor="w",pady=(4,9))
        slots=self.listing(box)
        for i,r in enumerate(self.e.cfg["classes"]):
            f=row(slots,6)
            label(f,r["name"]+"    "+" – ".join(r["time"])).pack(side="left")
            button(f,"编辑",lambda j=i:Editor(self,j,True)).pack(side="right")
            label(f,f"单节 {r.get('minimum',20)} 分 · 跨节 {r.get('cross',36)} 分   ",9,MUTED).pack(side="right")
        def bind_all(node,fn):
            node.bind("<MouseWheel>",fn)
            for child in node.winfo_children():bind_all(child,fn)
        for node in (slots,habits,areas):bind_all(node,node.wheel)
    def save(self,tab=None):
        self.e.commit(tab);self.build();self.paint()
    def preview(self,i):
        win=tk.Toplevel(self);win.title("模板预览 · 不发送到设备")
        image=h.render(self.e.cfg["habits"][i],self.e.data[1],datetime.now(c.ZONE))
        win.img=ImageTk.PhotoImage(image);tk.Label(win,image=win.img).pack()
    def remove(self,i):
        if messagebox.askyesno("删除打卡页","删除此页及其规则？Echo 中的记录会保留。",parent=self):
            self.e.cfg["habits"].pop(i);self.save(0)
    def show(self,t):
        if not self.e.screen.items(t):
            if t>=10:return self.preview(t-10)
            return messagebox.showinfo("版面预览","该版面已关闭或暂无内容。",parent=self)
        self.e.apply(t);self.paint()
    def refresh(self):
        self.e.due=0;self.e.request();self.paint()
    def connect(self):
        if self.e.proc:self.e.stop()
        else:
            try:
                self.e.connect(self.target.get().strip())
                self.e.cfg["target"]=self.target.get().strip()
                from engine import save
                save(self.e.file,self.e.cfg)
            except (ValueError,OSError) as exc:return error(self,exc)
        self.paint()
    def key(self,key):
        self.e.screen.key(key);self.paint()
    def paint(self):
        e=self.e
        im=e.screen.render()
        self.img=ImageTk.PhotoImage(im);self.display.configure(image=self.img)
        self.status.configure(text=e.status)
        self.device.configure(text=e.device)
        self.start.configure(text="断开设备" if e.proc else "连接设备")
        self.ip.configure(state="disabled" if e.proc else "normal")
        for b in (self.sync,self.login):b.configure(state="disabled" if e.busy else "normal")
        e.send(im)
    def poll(self):
        try:
            if self.e.poll():self.paint()
        finally:self.after(250,self.poll)
    def report_callback_exception(self,typ,value,tb):
        self.e.status="发生错误 · "+typ.__name__
        self.status.configure(text=self.e.status)
        (self.e.home/"error.log").write_text("".join(traceback.format_tb(tb))+typ.__name__,encoding="utf8")
    def close(self):
        self.e.stop();self.destroy()

def main():
    if sys.platform=="win32":
        handle=ctypes.windll.kernel32.CreateMutexW(None,False,"Local\\EchoNOTE4Desktop")
        if ctypes.windll.kernel32.GetLastError()==183:
            messagebox.showinfo("Echo","控制台已经打开，请切换至现有窗口。");return
    ui=UI(Engine())
    ui.mainloop()
if __name__=="__main__":main()
