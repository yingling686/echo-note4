import calendar,re,json,ipaddress
from datetime import datetime,timedelta
from pathlib import Path
from PIL import Image,ImageDraw
from core import ZONE,draw_text,face,clean

TEMPLATES=("今日进度","本周统计","月历打卡")
DAYS="一二三四五六日"
def preset(i):
    name,terms,finish,start,end,minutes=[
        ("晨间运动","跑步、晨跑、慢跑","跑完、完成、结束","06:00","09:00",20),
        ("每日阅读","阅读、读书","读完、阅读结束、完成","18:00","23:00",25),
        ("晚间练习","练习、训练","练完、完成、结束","17:00","22:00",30)
    ][i]
    return dict(enabled=False,name=name,terms=terms,finish=finish,exclude="计划、准备、讨论、取消、明天、建议",days=list(range(1,8)),start=start,end=end,minutes=minutes,total=False,template=TEMPLATES[i])

def defaults():
    rules=json.loads(Path(__file__).with_name("schedule.json").read_text("utf-8-sig"))
    return dict(target="",todo=True,alerts=True,comic=True,daily=True,clock=True,
                classes=rules,habits=[preset(i) for i in range(3)])

def words(s):
    return [w.strip().casefold() for w in re.split(r"[,，、;；]",s) if w.strip()]

def match_words(text,terms):
    return all(any(w in text.casefold() for w in words(group)) for group in terms.split("+"))

def clock(s):
    if not re.fullmatch(r"([01]\d|2[0-3]):[0-5]\d",s):raise ValueError("时间请用 08:30 这样的格式")
    return int(s[:2])*60+int(s[3:])

def validate(rule):
    if not 1<=len(rule["name"].strip())<=9:raise ValueError("名称请填写 1 至 9 个字")
    if rule["template"] not in TEMPLATES:raise ValueError("请选择模板")
    if not rule["days"]:raise ValueError("至少选择一天")
    if not all(words(g) for g in rule["terms"].split("+")) or not words(rule["finish"]):
        raise ValueError("请填写活动关键词和明确的完成词")
    span=clock(rule["end"])-clock(rule["start"])
    if span<=0:raise ValueError("结束时间应晚于开始时间，请在同一天内设置")
    if not 1<=rule["minutes"]<=span:raise ValueError("最低分钟数必须在 1 和时段总分钟数之间")

def target_ok(s):
    if re.fullmatch("[0-9a-fA-F]{12}",s):return True
    try:
        ip,sep,port=s.partition(":")
        ipaddress.IPv4Address(ip)
        return not sep or 1<=int(port)<=65535
    except ValueError:return False

NEG=re.compile(r"没(?:有)?(?:能|去)?|尚未|未完成|未能|还未|未开始|不曾|并未|打算|计划|预计|取消|明天|昨天|如果|[?？]|未.{0,4}(完|结束)|不打算")
def measure(rule,day,records,now):
    if day>now.date() or day.isoweekday() not in rule["days"]:return None
    midnight=datetime.combine(day,datetime.min.time(),tzinfo=ZONE)
    begin=midnight+timedelta(minutes=clock(rule["start"]))
    end=midnight+timedelta(minutes=clock(rule["end"]))
    spans=[]
    for ev in records:
        try:
            a,b=[datetime.fromisoformat(ev[k].replace("Z","+00:00")).astimezone(ZONE) for k in ("start_time","end_time")]
        except (KeyError,TypeError,AttributeError,ValueError):continue
        if a.date()!=day or b.date()!=day or b>now or b<=a:continue
        text=clean((ev.get("title") or "")+"。"+(ev.get("summary") or "")).casefold()
        if NEG.search(text) or any(w in text for w in words(rule["exclude"])):continue
        if not match_words(text,rule["terms"]) or not any(w in text for w in words(rule["finish"])):continue
        left,right=max(a,begin),min(b,end)
        if right>left:spans.append((left,right))
    if not rule["total"]:seconds=max(((b-a).total_seconds() for a,b in spans),default=0)
    else:
        seconds=0;last=begin
        for a,b in sorted(spans):
            seconds+=max(0,(b-max(last,a)).total_seconds())
            last=max(last,b)
    return int(seconds//60)

def render(rule,events,now):
    im=Image.new("L",(400,300),255)
    d=ImageDraw.Draw(im);today=now.date();goal=rule["minutes"]
    def txt(x,y,v,size=16,color=17):draw_text(d,x,y,str(v),size,color)
    def center(x,y,v,size=16,color=17):txt(round(x-face(size).getlength(str(v))/2),y,v,size,color)
    def value(day):
        if str(day) not in events:return None
        return measure(rule,day,events[str(day)],now)
    txt(14,10,rule["name"],22)
    center(268,15,rule["template"],15,68)
    txt(327,15,today.strftime("%m/%d"),15,51)
    d.line((14,40,386,40),51,2)
    kind=rule["template"]
    if kind==TEMPLATES[0]:
        m=value(today)
        ratio=min(1,(m or 0)/goal)
        box=(22,69,184,231)
        d.ellipse(box,outline=221,width=14)
        if ratio:d.arc(box,-90,-90+360*ratio,fill=17,width=14)
        center(103,122,"—" if m is None else f"{int(100*ratio)}%",30)
        center(103,168,"今日进度",15,68)
        state=("今日休息" if today.isoweekday() not in rule["days"] else "等待同步") if m is None else ("已打卡" if m>=goal else "未达标")
        txt(210,90,state,25)
        txt(210,137,f"{m if m is not None else '—'} / {goal} 分钟",18)
        txt(210,176,"累计时长" if rule["total"] else "最长单次",16,85)
        txt(210,207,"仅计明确完成记录",15,85)
    elif kind==TEMPLATES[1]:
        monday=today-timedelta(days=today.weekday())
        vs=[value(monday+timedelta(days=i)) for i in range(7)]
        txt(16,54,f"已达标 {sum(v is not None and v>=goal for v in vs)} 天",19)
        txt(253,57,f"目标 {goal} 分钟",16,68)
        for i,v in enumerate(vs):
            x=41+i*53
            d.rounded_rectangle((x-13,110,x+13,216),6,fill=238)
            if v:
                h=max(2,round(min(1,v/goal)*106))
                d.rounded_rectangle((x-13,216-h,x+13,216),min(5,h//2),fill=17 if v>=goal else 119)
            center(x,88,"—" if v is None else v,15)
            center(x,227,"今" if i==today.weekday() else DAYS[i],16)
    else:
        weeks=calendar.Calendar().monthdatescalendar(today.year,today.month)
        hits=0
        for i,ch in enumerate(DAYS):center(42+52*i,50,ch,15,68)
        for j,week in enumerate(weeks):
            for i,day in enumerate(week):
                if day.month!=today.month:continue
                x=42+52*i;y=73+j*31
                v=value(day);done=v is not None and v>=goal
                if done:hits+=1
                d.rounded_rectangle((x-21,y,x+21,y+26),5,fill=17 if done else 255,outline=17 if day==today else None,width=2)
                center(x,y+5,day.day,16,255 if done else (153 if v is None else 17))
        txt(274,274,f"达标 {hits} 天",15)
    d.line((14,264,386,264),119)
    txt(14,274,f"{rule['start']}–{rule['end']}    {'累计' if rule['total'] else '单次'} ≥ {goal} 分钟",15,51)
    return im
