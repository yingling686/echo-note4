"""Refresh the shared NOTE4 rendering and device logic from the NAS build."""
from pathlib import Path
s=Path('../app.py').read_text(encoding='utf8')
def sub(a,b,t=''):
    global s
    i=s.index(a); j=s.index(b,i)
    s=s[:i]+t+s[j:]
sub("def fetch(","def details(","from source import fetch\n\n")
sub("def todo_worker","COURSE=")
sub("def sync(now):","@lru_cache")
sub("def echo_layout","def page_header")
sub("        if len(past)>1","        pics=sorted")
sub("    def output_pages","    def key(")
sub("            if self.tab==ECHO:","                starts=","            if long_press:\n")
sub("        if tab==ECHO and rows:","        if tab==COMIC and rows:")
sub("        checked=self.db","        self.save()")
s=s[:s.index("def worker(")]
s=s.replace("self.rules=json.loads(Path(\"schedule.json\").read_text(encoding=\"utf-8-sig\"))","self.rules=self.config['classes']")
s=s.replace("if past and past[0]:self.history=past[0]","self.history=dict(past[0]) if past else {}")
s=s.replace("if not self.popup and", "if not self.popup and")
s=s.replace("if self.alerts and","if not self.config['alerts']:\n            self.alerts.clear()\n            self.popup=None\n        if self.alerts and")
s=s.replace('self.db["tasks"]={}','self.db["tasks"]={}')
s=s.replace("ROTATION=(TODO,COMIC,CARD,ECHO,CLOCK)","").replace("ROTATION","self.rotation")
s=s.replace("if self.tab==COMIC and self.images:","if self.tab==COMIC and self.images and COMIC in self.rotation:")
s=s.replace("if automatic and stamp","if automatic and stamp")
s=s.replace("self.tab,self.pos=TODO,0","self.tab,self.pos=0,0")
s=s.replace("        if tab==TODO:return self.list_pages","        if tab not in self.rotation:return []\n        if tab>=10:return [self.custom[tab]]\n        if tab==TODO:return self.list_pages")
s=s.replace("        if tab==CLOCK and rows:",'''        if tab==0:
            draw_text(d,29,106,"Echo   /   NOTE4",26)
            draw_text(d,30,156,"暂无可轮播内容" if self.rotation else "轮播已暂停",19,85)
            return im
        if tab>=10:return self.custom[tab].copy()
        if tab==CLOCK and rows:''')
s=s.replace("        self.path=path","        self.rotation=[]\n        self.custom={}\n        self.path=path")
s=s.replace("if self.tab in (CARD,COMIC,CLOCK)","if self.tab in (CARD,COMIC,CLOCK)")
s=s.replace('if coverage>=36:', 'if coverage>=rule.get("cross",36):').replace('if coverage<20 or','if coverage<rule.get("minimum",20) or')
s=s.replace("if overlap(rule)<10:return","if overlap(rule)<min(10,rule.get('minimum',20)):return")
s=s.replace('print("月课表",day[:7],len(self.marked),"节",len(self.review),"待核对",flush=True)','')
s=s.replace("        self.db.setdefault","        self.db.setdefault")
s=s.replace("if EXCLUDE.search(text) or not all(rx.search(text) for rx in (COURSE,ACTION,TEACH)):return",'''if EXCLUDE.search(text):return
    if rule.get("terms"):
        from habits import match_words
        if not match_words(text,rule["terms"]):return
    elif not all(rx.search(text) for rx in (COURSE,ACTION,TEACH)):return''')
s=s.replace('closing=CLOSING.search(text)','closing=CLOSING.search(text)\n    if rule.get("finish"):\n        closing=next(([w] for w in rule["finish"] if w in text),None)')
s=s.replace("self.db[\"tasks\"]={}","self.db[\"tasks\"]={}")
s=s.replace('json.dumps(self.db,ensure_ascii=False)','json.dumps(dict(self.db,tasks={}),ensure_ascii=False)')
s=s.replace('closing=next(([w] for w in rule["finish"] if w in text),None)','closing=next(([w] for w in rule["finish"] if w in text.casefold()),None)')
s=s.replace('slots=sum(overlap(r)>=10','slots=sum(overlap(r)>=min(10,r.get("minimum",20))')
s=s.replace('if self.tab==COMIC and self.images and COMIC in self.rotation:self.pending_images=pics','if self.tab==COMIC and self.images and COMIC in self.rotation:self.pending_images=pics')
Path('core.py').write_text(s,encoding='utf8')
