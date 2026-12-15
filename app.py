import calendar, hashlib, io, json, os, queue, re, signal, subprocess, sys, threading, time
from functools import lru_cache
from datetime import datetime, timedelta, timezone
from pathlib import Path
from urllib.request import HTTPRedirectHandler, build_opener
from urllib.parse import urlsplit
from PIL import Image, ImageDraw, ImageFont, ImageOps

ZONE = timezone(timedelta(hours=8))
DATA = Path(os.getenv("DATA_DIR", "data"))
FONT = "C:/Windows/Fonts/msyh.ttc" if os.name=="nt" else "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"
NEW, TODO, COMIC, CARD, CLOCK, ECHO = range(1,7)
ROTATION=(TODO,COMIC,CARD,ECHO,CLOCK)
PAGE_SECONDS=120
ALERT_SECONDS=12
LABEL = ["Echo", "新待办", "待办清单", "日记漫画", "日常", "月课表", "回响"]

def fetch(*args):
    result = subprocess.run([sys.executable,"-X","utf8","fetch.py",*args],
                            capture_output=True,timeout=50)
    if result.returncode:
        raise RuntimeError(args[0])
    return json.loads(result.stdout)

def details(kind, field, ids, key):
    if not ids: return []
    response = fetch(kind+"-detail","--"+field,*ids)
    return [x for x in response.get(key,[response]) if not x.get("error")]

def clean(s):
    return " ".join(re.sub(r"!\[.*?\]\(.*?\)|https?://\S+|[#*>\x60]","",s or "").split())

def echo_tasks(full=True):
    found={}
    for status,tab in (("pending",NEW),("open",TODO)):
        if not full and tab==TODO: continue
        extra=["--all"] if full else []
        rows=fetch("todos","--status",status,"--limit","100",*extra,"--refresh")["todos"]
        for row in rows:
            if row["status"]!=status or not row["text"].strip(): continue
            key=hashlib.sha256(json.dumps([row["recorded_at"],row["text"],row.get("source",{}).get("type")]).encode()).hexdigest()
            found[key]=[tab,row["text"].strip()]
    return found

def todo_worker(q):
    next_full=0
    while True:
        try:
            full=time.monotonic()>=next_full
            q.put({"found":echo_tasks(full),"full":full})
            if full: next_full=time.monotonic()+300
        except Exception as err:
            print("Echo 待办读取失败",type(err).__name__,flush=True)
            q.put("todo_failed")
        time.sleep(30)

COURSE=re.compile(r"知动|感统|个训|训练")
ACTION=re.compile(r"跳绳|圈圈|套圈|拿圈|捡圈|半跪|蹲起|抬腿|球拍|跪走|穿珠|拍球|仰卧起坐|沙袋|行走")
CLOSING=re.compile(r"下课|课后|课程(?:顺利)?结束|收尾|收整教具|收器材|结束道别|完成(?:了)?(?:一节|本节|全部训练)|训练(?:已)?结束|多轮训练完成")
TEACH=re.compile(r"带.{0,12}(?:上|做|完成|练|训练)|给.{1,10}上|指导|引导|口令|纠正|指令|带领")
EXCLUDE=re.compile(r"旁听|转述|代为转达|他人授课|同事(?:在|正在)?(?:带|给|上)|观摩|讨论|备课|准备上课|计划|预计|明天|昨日|昨天|取消|未完成|没(?:有)?完成|未下课|没(?:有)?下课|还没|尚未|将要|如果|[?？]")

def evidence(rule,event,now,rules=None):
    day=now.date()
    if day.isoweekday() not in rule["days"]: return
    def bounds(r):
        return [datetime.fromisoformat(f"{day}T{t}").replace(tzinfo=ZONE) for t in r["time"]]
    start,end=bounds(rule)
    if now<end:return
    def local(k):
        return datetime.fromisoformat(event[k].replace("Z","+00:00")).astimezone(ZONE)
    a,b=local("start_time"),local("end_time")
    if a.date()!=day or b.date()!=day or b>now or b<=a: return
    def overlap(r):
        x,y=bounds(r)
        return (min(y,b)-max(x,a)).total_seconds()/60
    if overlap(rule)<10:return
    text=clean((event.get("title") or "")+"。"+(event.get("summary") or ""))
    if EXCLUDE.search(text) or not all(rx.search(text) for rx in (COURSE,ACTION,TEACH)):return
    closing=CLOSING.search(text)
    actions=list(dict.fromkeys(ACTION.findall(text)))[:3]
    why="、".join(actions)
    span=a.strftime("%H:%M")+"–"+b.strftime("%H:%M")
    if not closing:return ("缺少收尾",span+"\n"+why)
    why+=" / "+closing[0]
    slots=sum(overlap(r)>=10 for r in (rules or [rule]) if day.isoweekday() in r["days"])
    coverage=overlap(rule)
    why+=f" {int(coverage)}分"
    if slots>1:
        if coverage>=36:
            return ("已打卡",span+"\n"+why)
        return ("待确认",span+"\n"+why)
    if coverage<20 or b>end+timedelta(minutes=15):
        return ("待确认",span+"\n"+why)
    return ("已打卡",span+"\n"+why)

class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self,*args): return None

def comic(diary):
    for url in re.findall(r"!\[[^\]]*\]\(([^)]+)\)",diary.get("content","")):
        u=urlsplit(url)
        if u.scheme!="https" or u.netloc!="echo-gz.tos-cn-guangzhou.volces.com": continue
        with build_opener(NoRedirect).open(url,timeout=12) as response:
            raw=response.read(12000001)
        if len(raw)>12000000: continue
        im=Image.open(io.BytesIO(raw))
        if im.width*im.height>16000000: continue
        im=ImageOps.exif_transpose(im).convert("L")
        return comic_pages(im)
    return []

def comic_pages(im):
    # Fit the full width and distribute overlapping crops without a redundant last page.
    h=max(1,round(400*im.height/im.width))
    if h>12000:return []
    scaled=im.resize((400,h),Image.Resampling.LANCZOS)
    if h<=300:
        page=Image.new("L",(400,300),255)
        page.paste(scaled,(0,(300-h)//2))
        return [page]
    count=(h+299)//300
    return [scaled.crop((0,y,400,y+300))
            for y in (round(i*(h-300)/(count-1)) for i in range(count))]

def list_pages(texts):
    pages=[]
    page=[]
    used=0
    for number,text in enumerate(texts,1):
        wrapped=lines(" ".join(text.split()),18) or [" "]
        for start in range(0,len(wrapped),8):
            part=wrapped[start:start+8]
            cost=22*len(part)+8
            if page and (len(page)>=5 or used+cost>216):
                pages.append(page)
                page=[];used=0
            page.append((number,part,start>0))
            used+=cost
    if page:pages.append(page)
    return pages

def class_status(checks,now,rules):
    stamps={}
    for rule in rules:
        if now.isoweekday() not in rule["days"]: continue
        title=rule["name"]+"  "+"–".join(rule["time"])
        hits=[hit for ev in checks if (hit:=evidence(rule,ev,now,rules))]
        rank={"缺少收尾":1,"待确认":2,"已打卡":3}
        stamps[title]=max(hits,key=lambda h:rank[h[0]],default=None)
    return stamps

def daily_card(body,tags):
    labels="  ".join("#"+tag for tag in dict.fromkeys(tags) if tag)
    return body.rstrip()+"\n"+(labels or "#未分类")

def daily_pages(card):
    rows=lines(card)
    while len(rows)>7:
        count=6 if len(rows)==8 and rows[-1].startswith("#") else 7
        yield "\n".join(rows[:count])
        rows=rows[count:]
    if rows:yield "\n".join(rows)

def sync(now):
    day=str(now.date())
    digest=fetch("digest","--date",day,"--refresh")
    if digest["events"] is None: raise PermissionError
    events=digest["events"]
    tags={x["event_id"]:x.get("tags") or [] for x in events}
    cards=[]; checks=[]
    for i in range(0,len(events),50):
        for ev in details("daily","event-id",[x["event_id"] for x in events[i:i+50]],"events"):
            for card in ev.get("deliverables",[]):
                body=clean(card["title"])+"\n"+clean(card.get("summary") or card.get("content"))
                cards.append(daily_card(body,[card.get("tag")] if card.get("tag") else tags[ev["event_id"]]))
            checks.append(ev)
    cards.extend(daily_card(clean(x["content"]),["碎碎念",*tags.get(x.get("event_id"),[])])
                 for x in digest.get("muses") or [])
    rules=json.loads(Path("schedule.json").read_text(encoding="utf-8-sig"))
    stamps=class_status(checks,now,rules)
    history={}
    if now.day>1:
        try:
            start=now.date().replace(day=1)
            end=now.date()-timedelta(days=1)
            past=fetch("digest","--from",str(start),"--to",str(end))["digests"]
            for entry in past:
                at=datetime.fromisoformat(entry["date"]+"T23:59:59+08:00")
                history[entry["date"]]=class_status(entry.get("events") or [],at,rules)
        except Exception as err:print("课表历史读取失败",type(err).__name__,flush=True)
    pictures=[]
    try:
        diaries=fetch("diary","--limit","3","--refresh")["diaries"]
        if diaries:
            newest=max(d["date"] for d in diaries)
            by_date={d["date"]:d for d in details("diary","diary-id",[d["diary_id"] for d in diaries],"diaries")}
            for date in sorted(by_date,reverse=True):
                if not pictures and date!=newest:break
                pictures.extend((date,page) for page in comic(by_date[date]))
    except Exception as err: print("漫画读取失败",type(err).__name__,flush=True)
    print("漫画轮播日期",pictures[0][0] if pictures else "暂无配图",flush=True)
    # 技能产物不能代表 App 的回响。没有可靠来源时保持空栏，清除旧轮播。
    return day,cards,pictures,stamps,history,[]

@lru_cache(maxsize=24)
def face(size):
    return ImageFont.truetype(FONT,size,index=0 if os.name=="nt" else 2)

def draw_text(d,x,y,s,size=19,color=0):
    font=face(size)
    d.text((x,y),s,font=font,fill=color,anchor="lt")

def lines(text,width=17):
    return [s[i:i+width] for s in text.splitlines() for i in range(0,len(s),width)]

def echo_layout(card):
    title=(card.get("title") or card.get("automation") or "回响").strip()
    rows=[(title,22)]
    for line in card["content"].splitlines():
        line=line.strip()
        if not line or re.fullmatch(r"[-:| ]{3,}",line):continue
        heading=line.startswith("#")
        line=re.sub(r"^#{1,6}\s*|^>\s*","",line).replace("**","").replace("__","")
        line=re.sub(r"!?(\[[^]]+\])\([^)]+\)",r"\1",line)
        line=re.sub(r"^[-*]\s+","• ",line)
        if len(rows)==1 and line==title:continue
        rows.append((line,20 if heading else 18))
    pages=[[]]
    y=47
    for line,size in rows:
        font=face(size)
        while line:
            n,hi=1,min(len(line),80)
            while n<hi:
                mid=(n+hi+1)//2
                if font.getlength(line[:mid])<=362:n=mid
                else:hi=mid-1
            if y+size+3>262:
                pages.append([])
                y=47
            pages[-1].append((y,line[:n],size))
            line=line[n:].lstrip()
            y+=size+7
    return pages

def page_header(d,tab,middle,right):
    draw_text(d,14,10,LABEL[tab],22)
    draw_text(d,132,15,middle,15,68)
    d.text((386,15),right,font=face(15),fill=51,anchor="rt")
    d.line((14,40,386,40),51,2)

class Screen:
    def __init__(self,path):
        self.path=path
        self.db=json.loads(path.read_text("utf8")) if path.exists() else {"tasks":{},"checks":{}}
        self.db.setdefault("echo_seen",{})
        self.db["tasks"]={}
        self.history={}
        self.focus=None
        self.marked=set()
        self.alerts=[]
        self.popup=None
        self.turn=-1
        self.cursors={}
        self.next_frame=time.monotonic()+PAGE_SECONDS
        self.todo_status="清单同步中"
        self.list_pages=[]
        self.pending_images=None
        self.tab,self.pos=TODO,0
        self.review={}
        self.action=None
        self.cards=[]; self.images=[]; self.stamps=[]
        self.outputs=[]
        self.part=0
        self.layout_key=None
        self.status="正在同步"
        self.day=""
        self.notice=""

    def save(self):
        temp=self.path.with_suffix(".tmp")
        temp.write_text(json.dumps(self.db,ensure_ascii=False),encoding="utf8")
        temp.replace(self.path)

    def sync_tasks(self,found,full=True):
        seen=self.db["echo_seen"]
        first=not self.db.get("initialized")
        if full:
            self.db["tasks"]={k:v for k,v in found.items() if v[0]==TODO}
            if self.popup and found.get(self.popup[0],[None])[0]!=NEW:
                self.popup=None
                self.next_frame=0
            self.alerts=[a for a in self.alerts if a[0] in found and found[a[0]][0]==NEW]
            self.todo_status=""
            self.list_pages=list_pages(v for t,v in self.db["tasks"].values() if t==TODO)
        for k,(tab,text) in found.items():
            if tab==NEW and not first and k not in seen:
                self.alerts.append((k,text))
            seen[k]=tab
        self.db["initialized"]=True
        self.save()
        if self.tab==TODO and self.pos>=len(self.items(TODO)):self.pos=0
        self.show_next()
        self.ensure_content()

    def show_next(self):
        if self.alerts and not self.popup and self.action is None:
            self.popup=self.alerts.pop(0)
            self.next_frame=time.monotonic()+ALERT_SECONDS

    def ensure_content(self):
        if self.popup:return
        if self.turn<0 or not self.items(self.tab):
            self.advance()

    def page_seconds(self):
        if self.tab==COMIC and self.images:
            current=self.images[self.pos][0]
            segments=sum(date==current for date,_ in self.images)
            return PAGE_SECONDS/segments
        return PAGE_SECONDS

    def advance(self,automatic=False):
        interrupted=bool(self.popup)
        self.focus=None
        self.action=None
        self.popup=None
        self.show_next()
        if self.popup:return True
        if interrupted and self.items(self.tab):
            self.next_frame=time.monotonic()+self.page_seconds()
            return True
        if self.tab==COMIC and self.images:
            stamp=self.images[self.pos][0]
            following=self.pos+1
            if automatic and stamp==self.images[0][0] and following<len(self.images) and self.images[following][0]==stamp:
                self.pos=following
                self.next_frame=time.monotonic()+self.page_seconds()
                return True
            if self.pending_images is not None:
                self.images=self.pending_images
                self.pending_images=None
        for i in range(len(ROTATION)):
            self.turn=(self.turn+1)%len(ROTATION)
            tab=ROTATION[self.turn]
            rows=self.items(tab)
            if not rows: continue
            self.tab=tab
            self.part=0
            self.pos=0 if tab==COMIC else self.cursors.get(tab,0)%len(rows)
            self.cursors[tab]=self.pos+1
            self.next_frame=time.monotonic()+self.page_seconds()
            return True
        self.tab,self.pos=TODO,0
        self.next_frame=time.monotonic()+self.page_seconds()
        return True

    def tick(self):
        return time.monotonic()>=self.next_frame and self.advance(automatic=True)

    def update(self,result):
        day,cards,pics,stamps,*past=result
        self.day=day
        self.rules=json.loads(Path("schedule.json").read_text(encoding="utf-8-sig"))
        self.stamps=[day]
        if past and past[0]:self.history=past[0]
        self.history[day]=stamps
        checked=self.db["checks"].setdefault(day,{})
        for title,hit in stamps.items():
            if hit and hit[0]=="已打卡":checked.setdefault(title,hit[1])
        self.save()
        self.review={}
        self.marked=set()
        for date,entries in {**self.history,**{k:self.history.get(k,{}) for k in self.db["checks"]}}.items():
            if date[:7]!=day[:7] or date>day:continue
            for i,rule in enumerate(self.rules):
                title=rule["name"]+"  "+"–".join(rule["time"])
                hit=entries.get(title)
                slot=(int(date[-2:]),i)
                if title in self.db["checks"].get(date,{}) or (hit and hit[0]=="已打卡"):
                    self.marked.add(slot)
                elif hit and hit[0]=="待确认":self.review[slot]=(date,title,hit[1])
        if self.focus not in self.review:
            self.focus=self.action=None
        print("月课表",day[:7],len(self.marked),"节",len(self.review),"待核对",flush=True)
        self.cards=[part for card in cards for part in daily_pages(card)]
        if len(past)>1 and past[1] is not None:
            if self.tab==ECHO and self.outputs:
                current=self.outputs[self.pos]["output_id"]
                match=next((i for i,c in enumerate(past[1]) if c["output_id"]==current),None)
                if match is None:self.part=0
                self.pos=match or 0
                self.cursors[ECHO]=self.pos+1
            if self.tab!=ECHO and past[1] and (not self.outputs or past[1][0]!=self.outputs[0]):
                self.cursors[ECHO]=0
            self.outputs=past[1]
        pics=sorted(pics,key=lambda page:page[0],reverse=True)
        if self.tab==COMIC and self.images:self.pending_images=pics
        else:self.images=pics
        self.status=datetime.now(ZONE).strftime("%H:%M 同步")
        if self.tab in (CARD,COMIC,CLOCK) and self.pos>=len(self.items(self.tab)): self.pos=0

        self.ensure_content()

    def items(self,tab):
        if tab==TODO:return self.list_pages
        if tab==COMIC:return self.images
        if tab==CARD:return self.cards
        if tab==ECHO:return self.outputs
        if tab==CLOCK:return self.stamps
        return []

    def output_pages(self):
        card=self.outputs[self.pos]
        key=(card["output_id"],card.get("title"),card["content"])
        if key!=self.layout_key:
            self.layout=echo_layout(card)
            self.layout_key=key
        self.part=min(self.part,len(self.layout)-1)
        return self.layout

    def key(self,key):
        long_press=key in ("LongUp","LongDown")
        if long_press and (self.popup or self.tab not in (COMIC,ECHO)):return
        if self.popup:
            self.advance()
            return
        if self.tab in (COMIC,ECHO) and key!="Confirm":
            rows=self.items(self.tab)
            if not rows:return
            step=1 if key.endswith("Down") else -1
            if self.tab==ECHO:
                if long_press:
                    self.pos=(self.pos+step)%len(rows)
                    self.part=0
                    self.cursors[ECHO]=self.pos+1
                else:
                    self.part=max(0,min(self.part+step,len(self.output_pages())-1))
            elif long_press:
                starts=[i for i,(day,_) in enumerate(rows) if not i or day!=rows[i-1][0]]
                current=max(i for i,start in enumerate(starts) if start<=self.pos)
                self.pos=starts[(current+step)%len(starts)]
            else:
                target=self.pos+step
                if 0<=target<len(rows) and rows[target][0]==rows[self.pos][0]:
                    self.pos=target
            self.next_frame=time.monotonic()+PAGE_SECONDS
            return
        if self.tab==CLOCK and self.review:
            if key!="Confirm":
                slots=sorted(self.review)
                if self.focus is None:self.focus=slots[0 if key=="Down" else -1]
                else:self.focus=slots[(slots.index(self.focus)+(1 if key=="Down" else -1))%len(slots)]
                self.action=None
            elif self.focus is None:
                self.advance()
                return
            elif self.action is None:
                self.action=1
            else:
                date,title,info=self.review.pop(self.focus)
                self.db["checks"].setdefault(date,{})[title]="手动确认 "+info
                self.marked.add(self.focus)
                self.save()
                self.focus=self.action=None
                self.show_next()
            if not self.popup:self.next_frame=time.monotonic()+self.page_seconds()
        elif key=="Confirm":
            self.advance()
        else:
            rows=self.items(self.tab)
            self.pos=(self.pos+(1 if key=="Down" else -1))%max(1,len(rows))
            self.cursors[self.tab]=self.pos+1
            self.next_frame=time.monotonic()+self.page_seconds()

    def month_table(self):
        im=Image.new("L",(400,300),255)
        d=ImageDraw.Draw(im)
        today=datetime.fromisoformat(self.day)
        n=calendar.monthrange(today.year,today.month)[1]
        xs=[75+round(i*324/n) for i in range(n+1)]
        top=55
        height=26
        bottom=top+height*len(self.rules)
        draw_text(d,6,6,f"{today.year} 年 {today.month} 月课表",17,17)
        draw_text(d,224,8,f"已上 {len(self.marked)} 节    待核 {len(self.review)} 节",13,51)
        d.rectangle((0,30,399,top),fill=221)
        d.line((0,30,75,top),68)
        draw_text(d,43,32,"日期",10)
        draw_text(d,5,43,"时间",10)
        num=ImageFont.truetype(FONT,9)
        for day in range(1,n+1):
            x,x1=xs[day-1],xs[day]
            mid=(x+x1)//2
            if today.replace(day=day).weekday()>=5:d.rectangle((x,top,x1,bottom),fill=204)
            if day==today.day:
                d.rectangle((x,30,x1,top),fill=17)
                d.rectangle((x,top,x1,bottom),outline=34,width=2)
            color=255 if day==today.day else 0
            digits=str(day)
            width=round(num.getlength(digits))
            tile=Image.new("L",(width+2,15),0)
            ImageDraw.Draw(tile).text((1,0),digits,font=num,fill=255,stroke_width=0)
            tile=tile.crop(tile.getbbox()).resize((min(x1-x-2,8 if day>9 else 5),10),Image.Resampling.LANCZOS)
            im.paste(color,(mid-tile.width//2,37,mid-tile.width//2+tile.width,47),tile)
            d.line((x,30,x,bottom),102)
            for r in range(len(self.rules)):
                y=top+r*height
                slot=(day,r)
                if slot in self.marked:
                    d.line((x+2,y+13,mid-1,y+17,x1-2,y+8),0,2)
                elif slot in self.review:
                    if slot==self.focus:d.rectangle((x+1,y+1,x1-1,y+height-1),fill=17)
                    draw_text(d,mid-3,y+7,"?",13,255 if slot==self.focus else 17)
        for i,rule in enumerate(self.rules):
            y=top+height*i
            draw_text(d,3,y+8,"–".join(rule["time"]),11,17)
            d.line((0,y,399,y),85)
        d.rectangle((0,30,399,bottom),outline=51)
        if self.focus:
            day,r=self.focus
            hint=f"{day} 日 第 {r+1} 节   "+("再按确认记为已上   上下取消" if self.action else "上下切换    确认核对")
        else:
            hint="灰底为周末    "+("上下核对问号    " if self.review else "")+"确认切换栏目"
        draw_text(d,7,275,hint,13,51)
        return im

    def render(self):
        im=Image.new("L",(400,300),255)
        d=ImageDraw.Draw(im)
        tab=self.tab
        rows=self.items(tab)
        p=self.pos
        if self.popup:
            d.rounded_rectangle((12,12,387,287),12,outline=34,width=2)
            d.rounded_rectangle((14,14,385,61),10,fill=34)
            draw_text(d,28,26,"Echo   新待办提醒",22,255)
            body=lines(self.popup[1])
            for i,line in enumerate(body[:6]):
                draw_text(d,28,77+i*28,line[:16]+"…" if i==5 and len(body)>6 else line,20,17)
            draw_text(d,28,254,"请在 Echo 中处理     确认键关闭",16,85)
            return im
        if tab==CLOCK and rows:return self.month_table()
        if tab==ECHO and rows:
            pages=self.output_pages()
            stamp=str(rows[p].get("created_at",""))
            try:stamp=datetime.fromisoformat(stamp.replace("Z","+00:00")).astimezone(ZONE).date().isoformat()
            except ValueError:stamp=""
            page_header(d,tab,f"第 {p+1}/{len(rows)} 张",stamp)
            for y,line,size in pages[self.part]:
                draw_text(d,19,y,line,size,0 if size>18 else 17)
            d.line((14,264,386,264),119)
            draw_text(d,15,274,f"第 {self.part+1}/{len(pages)} 屏",15,68)
            draw_text(d,108,274,"短按翻屏   长按换卡   确认换栏",15,68)
            return im
        if tab==COMIC and rows:
            return rows[p%len(rows)][1].copy()
        if tab==TODO and rows:
            page=rows[p]
            page_header(d,tab,f"共 {len(self.db['tasks'])} 条",self.todo_status or f"第 {p+1}/{len(rows)} 页")
            gap=(218-sum(22*len(part) for _,part,_ in page))//len(page)
            y=43
            for i,(num,part,continued) in enumerate(page):
                top=y+gap//2
                d.rounded_rectangle((13,top,42,top+20),4,fill=221)
                label="续" if continued else str(num)
                draw_text(d,18 if len(label)>1 else 22,top+3,label,14,17)
                for j,line in enumerate(part):
                    draw_text(d,51,top+j*22,line,18,0)
                y+=len(part)*22+gap
                if i+1<len(page): d.line((14,y-2,386,y-2),187)
            d.line((14,264,386,264),119)
            draw_text(d,15,274,"上下翻页     确认切换栏目",15,68)
            return im
        page_header(d,tab,f"第 {p+1}/{len(rows)} 页" if rows else "",
                    self.todo_status if tab==TODO and self.todo_status else self.status)
        hint="上下翻页     确认切换栏目"
        if not rows or p>=len(rows):
            body=(self.todo_status or "清单暂无待办") if tab==TODO else "暂无内容"
        else:
            body=rows[p]
        for i,line in enumerate(lines(body)[:5 if self.action is not None else 7]):
            if line.startswith("#"):draw_text(d,19,62+i*28,line,17,68)
            else:draw_text(d,19,60+i*28,line,20,17)
        d.line((16,265,384,265),153)
        draw_text(d,17,274,hint,16,68)
        return im

def worker(q):
    while True:
        try: q.put(sync(datetime.now(ZONE)))
        except Exception as e:
            print("同步失败",type(e).__name__,flush=True)
            q.put("failed")
        time.sleep(300)

def run():
    os.umask(0o077)
    DATA.mkdir(exist_ok=True)
    screen=Screen(DATA/"state.json")
    q=queue.Queue()
    threading.Thread(target=todo_worker,args=(q,),daemon=True).start()
    threading.Thread(target=worker,args=(q,),daemon=True).start()
    signal.signal(signal.SIGTERM,lambda *_:sys.exit())
    bridge=os.getenv("BRIDGE","./bridge")
    while True:
        command=[sys.executable,"adapter.py"] if bridge=="adapter" else [bridge,os.environ["NOTE4_TARGET"]]
        proc=subprocess.Popen(command,stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE,text=True,encoding="utf8")
        def reader(p):
            for line in p.stdout: q.put(line.strip())
            q.put("end")
        threading.Thread(target=reader,args=(proc,),daemon=True).start()
        ready=False
        pending=False
        paused=False
        last=None
        try:
            while True:
                try:event=q.get(timeout=1)
                except queue.Empty:
                    if not ready or pending or not screen.tick(): continue
                    event="tick"
                if isinstance(event,dict):
                    screen.sync_tasks(**event)
                    print("Echo 原生待办同步完成",len(event["found"]),"条",flush=True)
                elif event=="todo_failed":screen.todo_status="待办同步失败"
                if event=="end":
                    print("NOTE4 未连接，稍后重试" if not paused else "NOTE4 已退出",flush=True)
                    break
                if event=="paused": paused=True; continue
                if event=="ready":
                    ready=True
                    print("NOTE4 已连接",flush=True)
                if event=="shown":
                    pending=False
                    print("NOTE4 显示完成",sent_label,"gray16",flush=True)
                if event=="failed":
                    screen.status="同步失败"
                    if screen.day!=str(datetime.now(ZONE).date()):
                        screen.stamps=[]
                        screen.focus=screen.action=None
                        screen.review={}
                if isinstance(event,tuple):
                    screen.update(event)
                    print("Echo 同步完成 日常",len(event[1]),"回响",len(screen.outputs),"漫画",len(event[2]),"课表",len(event[3]),flush=True)
                elif event in ("Up","Down","LongUp","LongDown","Confirm") and ready and not pending:
                    screen.key(event)
                if ready and not pending:
                    im=screen.render()
                    if im.tobytes()!=last:
                        path=DATA/"screen.png"
                        sent_label=LABEL[NEW if screen.popup else screen.tab]
                        if not screen.popup:
                            sent_label+=f" {screen.pos+1}/{len(screen.items(screen.tab))} {screen.page_seconds():g}s"
                        if screen.tab==COMIC and not screen.popup:
                            sent_label+=" "+screen.images[screen.pos][0]
                        if screen.tab==ECHO and not screen.popup:
                            sent_label+=f" 第{screen.part+1}/{len(screen.output_pages())}屏"
                        im.save(path)
                        proc.stdin.write(str(path)+"\n")
                        proc.stdin.flush()
                        pending=True
                        last=im.tobytes()
        finally:
            proc.stdin.close()
            try: proc.wait(6)
            except subprocess.TimeoutExpired: proc.terminate()
        if paused:
            print("设备主动退出，重启服务后恢复",flush=True)
            while True:
                event=q.get()
                if isinstance(event,tuple): screen.update(event)
                if isinstance(event,dict): screen.sync_tasks(**event)
        time.sleep(30)

if __name__=="__main__": run()
