"""Read Echo with the official skill. All CLI calls run on one background thread."""
import contextlib,io,sys,json,threading
from datetime import timedelta
import auth,fetch as cli
lock=threading.Lock()
auth.SCOPES="profile daily:read diary:read muse:read todo:read"
def call(fn,args):
    with lock,contextlib.redirect_stdout(io.StringIO()) as out,contextlib.redirect_stderr(io.StringIO()):
        saved=sys.argv
        try:
            sys.argv=["withecho",*args]
            fn()
            return json.loads(out.getvalue())
        except SystemExit:
            raise RuntimeError("请检查 Echo 授权或网络") from None
        finally:sys.argv=saved

def fetch(*args):return call(cli.main,args)
def login():return call(auth.login,[])
def status():return call(auth.status,[])

def read(now,config):
    import core as c
    day=now.date()
    cards=[];pics=[];events={};warnings=[]
    if config["daily"] or config["clock"] or any(r["enabled"] for r in config["habits"]):
        data=fetch("digest","--date",str(day),"--refresh")
        if data.get("events") is None:raise RuntimeError("缺少日常读取权限")
        rows=data['events']
        events[str(day)]=rows
        if config["daily"]:
            tags={r["event_id"]:r.get("tags") or [] for r in rows}
            try:
                for i in range(0,len(rows),50):
                    for ev in c.details("daily","event-id",[r["event_id"] for r in rows[i:i+50]],"events"):
                        for item in ev.get("deliverables") or []:
                            body=c.clean(item["title"])+"\n"+c.clean(item.get("summary") or item.get("content"))
                            cards.append(c.daily_card(body,[item["tag"]] if item.get("tag") else tags.get(ev["event_id"],[])))
                cards.extend(c.daily_card(c.clean(x["content"]),["碎碎念",*tags.get(x.get("event_id"),[])]) for x in data.get("muses") or [])
            except Exception:warnings.append("日常")
        start=min(day.replace(day=1),day-timedelta(days=day.weekday()))
        if (config["clock"] or any(r["enabled"] for r in config["habits"])) and start<day:
            try:
                past=fetch("digest","--from",str(start),"--to",str(day-timedelta(days=1)))["digests"]
                for entry in past:events[entry["date"]]=entry.get("events") or []
            except Exception:warnings.append("历史")
    if config["comic"]:
        try:
            diaries=fetch("diary","--limit","3","--refresh")["diaries"]
            if diaries:
                latest=max(d["date"] for d in diaries)
                full=c.details("diary","diary-id",[d["diary_id"] for d in diaries],"diaries")
                for d in sorted(full,key=lambda x:x["date"],reverse=True):
                    if not pics and d["date"]!=latest:break
                    pics.extend((d["date"],p) for p in c.comic(d))
        except Exception:warnings.append("漫画")
    return str(day),events,cards,pics,warnings
