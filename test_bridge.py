import socket, struct, threading, time, tempfile, subprocess, os, json
from pathlib import Path
import app
def wait(fn, seconds=15):
    end=time.monotonic()+seconds
    while time.monotonic()<end:
        try:
            result=fn()
            if result:return result
        except (OSError,KeyError,ValueError,TypeError):pass
        time.sleep(.1)
    raise AssertionError('Timed out waiting for test condition')

class Peer:
    def __init__(self, busy=False):
        self.sock=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);self.sock.bind(('127.0.0.1',0));self.sock.settimeout(.2)
        self.running=True;self.busy=busy;self.client=None;self.cid=0x1122334455667788
        self.connects=0;self.closes=0;self.formats=[];self.images=[];self.audio=[];self.fail_next=False;self.event_seq=1000
        self.image=0;self.playback=0;self.bitmap=0;self.chunks={};self.error=None
        self.thread=threading.Thread(target=self.loop,daemon=True);self.thread.start()
    def packet(self,kind,seq,body):return b'ZL'+bytes([1,kind])+struct.pack('>QI',self.cid,seq)+body
    def send(self,kind,seq,body):self.sock.sendto(self.packet(kind,seq,body),self.client)
    def key(self,key,action=1):
        self.event_seq+=1;self.send(14,self.event_seq,bytes([key,action]))
    def loop(self):
        try:
            while self.running:
                try:b,client=self.sock.recvfrom(1201)
                except (socket.timeout,ConnectionResetError):continue
                if len(b)<16 or b[3]&128:continue
                self.client=client;kind=b[3];seq=int.from_bytes(b[12:16],'big');body=b[16:];reply=b'\0'
                if kind==1:
                    reply+=bytes([int(self.busy),12])+b'aabbccddeeff'+bytes([4])+b'TEST'+struct.pack('>HH',400,300)+bytes(8)
                elif kind==2:self.connects+=1
                elif kind==3:pass
                elif kind==4:self.closes+=1
                elif kind==16:reply+=bytes([0,85,170,255])+bytes(i*17 for i in range(16))
                elif kind==15:reply+=bytes([70,0,195])
                elif kind==5:
                    self.formats.append(body[0])
                    if self.image!=seq:
                        self.image=seq;self.images.append(seq);self.bitmap=0;self.chunks={}
                    if self.fail_next:
                        self.fail_next=False;reply=bytes([5])
                elif kind==6:
                    self.chunks[seq]=body;self.bitmap|=1<<seq;continue
                elif kind==7:reply+=bytes([3])+self.bitmap.to_bytes(8,'big')
                elif kind==8:self.playback=seq;self.audio.append(seq)
                elif kind==9:continue
                elif kind in (10,11):
                    self.send(kind|128,seq,reply)
                    self.event_seq+=1
                    self.send(13,self.event_seq,self.playback.to_bytes(4,'big')+bytes([2,0]));self.playback=0;continue
                elif kind==12:
                    reply+=bytes([2,3,0])+self.image.to_bytes(4,'big')+self.bitmap.to_bytes(8,'big')+self.playback.to_bytes(4,'big')+self.image.to_bytes(4,'big')+bytes([0])+bytes(5)
                else:continue
                self.send(kind|128,seq,reply)
        except Exception as e:
            if self.running:self.error=e
    def close(self):self.running=False;self.thread.join(1);self.sock.close()
def test():
    with tempfile.TemporaryDirectory() as tmp:
        path=Path(tmp)/'state.json'
        s=app.Screen(path)
        sample=('2026-12-13',['复盘\n今天的课程记录'],[],{'第 1 节课  08:30–09:15':('已打卡','08:30–09:15 跳绳 / 下课')})
        initial={'1':[1,'历史待处理'],'2':[2,'检查教室设备']}
        s.sync_tasks(initial)
        s.update(sample)
        assert not s.popup and s.tab==app.TODO
        assert s.items(app.NEW)==[] and s.items(app.TODO)==[[(1,['检查教室设备'],False)]]
        s.render().save('preview.png')
        s.key('Confirm')
        assert s.tab==app.CARD
        s=app.Screen(path)
        s.sync_tasks(initial)
        assert not s.popup
        r=json.loads(Path('schedule.json').read_text('utf8'))
        assert len(r)==8 and r[-1]['time'][1]=='17:00'
        now=app.datetime.fromisoformat('2026-12-14T09:20+08:00')
        ev=dict(start_time='2026-12-14T00:30Z',end_time='2026-12-14T01:15Z',summary='带孩子上知动课，进行跳绳训练后下课。')
        assert app.evidence(r[0],ev,now,r)[0]=='已打卡'
        assert app.evidence(r[0],dict(ev,summary='带孩子上知动课，进行跳绳训练'),now,r)[0]=='缺少收尾'
        long=dict(ev,end_time='2026-12-14T02:10Z')
        later=now+app.timedelta(hours=2)
        for rule in r[:2]:
            assert app.evidence(rule,long,later,r)[0]=='已打卡'
        assert app.evidence(r[1],dict(long,end_time='2026-12-14T02:01Z'),later,r)[0]=='已打卡'
        assert app.evidence(r[1],dict(long,end_time='2026-12-14T02:00Z'),later,r)[0]=='待确认'
        assert not app.evidence(r[2],long,later,r)
        assert not app.evidence(r[0],dict(ev,summary='旁听同事带孩子上知动课进行跳绳训练后下课'),now,r)
        assert not app.evidence(r[1],ev,now+app.timedelta(hours=2))
        assert not app.evidence(r[0],ev,now-app.timedelta(minutes=8))
        for text in ['我没上完课','我计划上完课','他上完课','我昨天上完课了','我上完课了吗？','我准备上课','学生下课了']:
            assert not app.evidence(r[0],dict(ev,summary=text),now)
        today=str(app.datetime.now(app.ZONE).date())
        checks=(today,[],[],{'第 1 节课  08:30–09:15':('待确认','08:30–09:55 跳绳 / 下课')})
        s.update(checks)
        s.key('Confirm')
        assert s.tab==app.CLOCK
        s.key('Down');s.key('Confirm');s.key('Confirm')
        assert (int(today[-2:]),0) in s.marked
        s=app.Screen(path)
        s.update(checks)
        assert (int(today[-2:]),0) in s.marked and not s.review
        fresh={'3':[1,'整理下次教研会的会议纪要'],'4':[1,'检查教室设备']}
        s.sync_tasks(initial)
        s.sync_tasks(fresh,False)
        assert s.popup[0]=='3' and s.action is None
        s.render().save("popup.png")
        s.key('Confirm')
        assert s.popup[0]=='4' and s.items(app.TODO)==[[(1,['检查教室设备'],False)]]
        s.next_frame=0;s.tick()
        assert s.popup is None and s.items(app.NEW)==[]
        s.images=[('2026-12-14',app.Image.new('L',(400,300),255))]
        s.cards=['甲','乙']
        tabs=[]
        for _ in range(12):
            s.next_frame=0;s.tick();tabs.append(s.tab);s.render()
        assert set(tabs)==set(app.ROTATION)-{app.ECHO} and tabs[:4]==tabs[4:8]
        tagged=app.daily_card("甲"*119,["教学","教学"])
        assert list(app.daily_pages(tagged))[-1]=="甲"*17+"\n#教学"
        assert app.LABEL[app.TODO]=="待办清单"
        outputs=[dict(output_id=str(i),title="本周回顾",content="课堂记录"*100+"全文结束") for i in range(2)]
        reader=app.Screen(Path(tmp)/"read.json")
        reader.update((*sample,{},outputs))
        reader.advance()
        assert reader.tab==app.ECHO and reader.part==0 and reader.page_seconds()==120
        first=reader.render().tobytes()
        assert reader.output_pages()[-1][-1][1].endswith("全文结束")
        for tab in (app.TODO,app.CARD,app.ECHO):
            reader.tab=tab
            assert reader.render().crop((14,40,387,41)).getextrema()==(51,51)
        reader.key("Down")
        assert reader.part==1 and reader.render().tobytes()!=first
        reader.update((*sample,{},outputs))
        reader.popup=("test","新待办")
        reader.key("Confirm")
        assert reader.tab==app.ECHO and reader.part==1
        reader.key("Up")
        assert reader.render().tobytes()==first
        reader.key("Up")
        assert (reader.pos,reader.part)==(0,0)
        for _ in range(len(reader.output_pages())+1):reader.key("Down")
        assert (reader.pos,reader.part)==(0,len(reader.output_pages())-1)
        reader.key("LongDown")
        assert (reader.pos,reader.part)==(1,0)
        reader.key("Down");reader.key("LongUp")
        assert (reader.pos,reader.part)==(0,0)
        reader.next_frame=0;reader.tick()
        assert reader.tab==app.CLOCK
        reader.advance();reader.advance()
        assert reader.tab==app.ECHO and reader.pos==1 and reader.part==0
        reader.update((*sample,{},[]))
        assert reader.tab==app.CLOCK and not reader.items(app.ECHO)
        reader.key("Confirm")
        assert reader.tab==app.CARD
        reader.key("Confirm")
        assert reader.tab==app.CLOCK
        s.sync_tasks({**initial,**fresh})
        assert not s.popup
        s=app.Screen(path)
        s.sync_tasks({**initial,**fresh})
        assert not s.popup and s.items(app.TODO)==[[(1,['检查教室设备'],False)]]
        texts=[f"第{i}条待办" for i in range(11)]
        assert list(map(len,app.list_pages(texts)))==[5,5,1]
        long_text="甲"*200
        assert "".join(line for pg in app.list_pages([long_text]) for _,part,_ in pg for line in part)==long_text
        im=app.Image.new("L",(400,600))
        for y in range(600):im.paste(y%256,(0,y,400,y+1))
        pages=app.comic_pages(im)
        assert len(pages)==2 and pages[0].getpixel((0,299))==299%256 and pages[1].getpixel((0,0))==300%256
        s.images=[(dt,page) for dt in ("14","13") for page in pages]
        s.update((sample[0],sample[1],s.images,sample[3]));s.cursors={};s.turn=-1;s.tab=app.TODO
        order=[]
        for i in range(10):
            s.next_frame=0;s.tick();order.append((s.tab,s.pos))
            expected=60 if s.tab==app.COMIC else 120
            assert expected-1<s.next_frame-time.monotonic()<=expected
        assert order[:5]==[(2,0),(3,0),(3,1),(4,0),(5,0)],order
        assert order[6:8]==[(3,0),(3,1)]
        s.advance();s.advance()
        assert s.tab==app.COMIC and s.pos==0
        s.key("Up")
        assert s.pos==0
        s.key("Down");s.key("Down")
        assert s.pos==1 and 119<s.next_frame-time.monotonic()<=120
        s.key("LongDown")
        assert s.pos==2
        s.key("Down");s.key("LongUp")
        assert s.pos==0
        s.key("LongUp")
        assert s.pos==2
        s.key("Up");s.next_frame=0;s.tick()
        assert s.tab==app.CARD
        s.update((sample[0],sample[1],s.images+[("15",x) for x in pages],sample[3]))
        for _ in range(3):s.advance()
        assert s.tab==app.COMIC and s.images[s.pos][0]=="15"
        s.update(sample)
        s.advance()
        assert not s.images
        s.tab=app.COMIC
        for segments in (1,2,3,4):
            s.images=[("14",pages[0])]*segments+[("13",pages[1])]
            for j in range(segments):
                s.pos=j
                assert s.page_seconds()==120/segments
        s.tab=app.TODO;s.pos=0;s.db["tasks"]={str(k):[2,v] for k,v in enumerate(texts[:5])}
        s.list_pages=app.list_pages(["整理周会纪要","查看下周课程安排，确认教室和设备是否准备齐全","归档本周活动照片","核对培训签到表","准备明日课件"])
        s.render().save('list-test.png')
        peer=Peer()
        try:
            exe='sdk/target/release/bridge'+('.exe' if os.name=='nt' else '')
            os.environ['NOTE4_TARGET']='127.0.0.1:'+str(peer.sock.getsockname()[1])
            cmd=['python','adapter.py'] if os.getenv('NOTE4_BRIDGE') else [exe,os.environ['NOTE4_TARGET']]
            with subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as p:
                assert p.stdout.readline().strip()=='ready'
                for k,key in enumerate(['Up','Down','Confirm'],1):
                    p.stdin.write('list-test.png\n');p.stdin.flush()
                    assert p.stdout.readline().strip()=='shown'
                    peer.key(k)
                    assert p.stdout.readline().strip()==key
                for k,key in enumerate(["LongUp","LongDown"],1):
                    peer.key(k,2)
                    assert p.stdout.readline().strip()==key
                p.stdin.write('\n');p.stdin.flush()
                assert p.wait(6)==0
            assert peer.closes and not peer.error
            assert set(peer.formats)=={4},peer.formats
        finally: peer.close()
        print('PASS gray16, alerts, 120s carousel, comic continuity, list pagination, persistence, schedule, buttons')
if __name__=='__main__': test()
