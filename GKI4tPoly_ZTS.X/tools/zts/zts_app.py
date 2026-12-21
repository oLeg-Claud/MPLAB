import csv
import datetime
import queue
import sys
import threading
import time
import tkinter as tk
from pathlib import Path
from tkinter import ttk, filedialog, messagebox
import serial
import serial.tools.list_ports
import protocol as proto

BASE=Path(sys.executable if getattr(sys,'frozen',False) else __file__).resolve().parent
MODES={'СП по периоду':'auto','До первой СП':'wait','Передатчик базы выкл.':'off'}

class App:
    def __init__(self,root):
        self.root=root
        root.title('Стенд ГКИ    /    Имитатор ЗТС     •     0x3B   v1   •   LTC2942   •   Flash 32 / 64 МиБ')
        root.geometry('1160x810')
        root.minsize(1040,730)
        root.configure(bg='#eff3f6')
        style=ttk.Style()
        style.theme_use('clam')
        style.configure('.',font=('Segoe UI',10),background='#eff3f6',foreground='#163549')
        style.configure('TButton',padding=(10,6),background='#dee8ee')
        style.configure('Run.TButton',background='#006f71',foreground='white')
        style.map('Run.TButton',background=[('active','#005658'),('disabled','#a3b5bc')])
        style.configure('Treeview',rowheight=25,background='white',fieldbackground='white')
        style.configure('Treeview.Heading',font=('Segoe UI',9,'bold'))
        box=ttk.Frame(root,padding=16)
        box.pack(fill='both',expand=True)
        top=ttk.Frame(box)
        top.pack(fill='x')
        ttk.Label(top,text='ЗТС   /   Проверка ГКИ',font=('Segoe UI Semibold',17)).pack(side='left')
        ttk.Label(top,text='0x3B   •   125 000 бод   •   8N1').pack(side='right')
        bar=ttk.Frame(box)
        bar.pack(fill='x',pady=(10,8))
        self.inputs=[]
        def field(i,title,default,width,values=None):
            ttk.Label(bar,text=title).grid(row=0,column=i,sticky='w')
            v=tk.StringVar(value=default)
            w=ttk.Combobox(bar,textvariable=v,values=values,width=width,state='readonly') if values is not None else ttk.Entry(bar,textvariable=v,width=width)
            w.grid(row=1,column=i,padx=(0,10),sticky='ew')
            self.inputs.append(w)
            return v
        self.port=field(0,'Порт','',9,[])
        self.fmt=field(1,'Формат','13',7,[str(f) for f in proto.FORMATS])
        self.car=field(2,'Несущая, Гц','16',10,proto.CARRIERS)
        self.code=field(3,'Кодировка',proto.CODEBOOKS[0],10,proto.CODEBOOKS)
        self.interval=field(4,'Опрос, мс','2097',10)
        self.limit=field(5,'Порог, мс','12',10)
        self.mode=field(6,'Передача','СП по периоду',24,list(MODES))
        self.inputs.pop()
        self.refresh=ttk.Button(bar,text='Обновить порты',command=self.ports)
        self.refresh.grid(row=1,column=7)
        self.ports()
        self.timing=ttk.Label(box,font=('Segoe UI Semibold',10),foreground='#006c72')
        self.timing.pack(fill='x',pady=(1,5))
        for v in (self.fmt,self.car,self.code):
            v.trace_add('write',self.show_timing)
        self.show_timing()
        actions=ttk.Frame(box)
        actions.pack(fill='x',pady=5)
        def button(text,fn,style='TButton'):
            b=ttk.Button(actions,text=text,command=fn,style=style)
            b.pack(side='left',padx=(0,7))
            return b
        self.run=button('Начать опрос',self.start,'Run.TButton')
        self.pause=button('Пауза опроса',self.toggle)
        self.stop=button('Завершить опрос',self.cancel_task)
        style.configure('Device.TButton',foreground='#942e10',background='#ffe4d5')
        self.device=button('Остановить прибор',self.request_stop,'Device.TButton')
        self.save=button('Считать память',self.download)
        self.flash=button('Сверить Flash по COM…',lambda:self.archive(True))
        self.dump=button('Сверить дамп…',lambda:self.archive(False))
        self.clock=ttk.Label(top,text='Ожидание СП',foreground='#006c72')
        self.clock.pack(side='right',padx=26)
        service=ttk.Frame(box)
        service.pack(fill='x',pady=(1,3))
        self.query=ttk.Button(service,text='Состояние ГКИ',command=self.query_state)
        self.query.pack(side='left',padx=(0,10))
        self.erase=ttk.Button(service,text='Стереть память…',command=self.request_erase,style='Device.TButton')
        self.erase.pack(side='right',padx=(8,0))
        self.wire=ttk.Label(service,font=('Consolas',10),foreground='#005c64',
                            text='37 05 D7 83   •   Запрос состояния без запуска записи')
        self.wire.pack(side='left')
        self.cards=[]
        panel=ttk.Frame(box)
        panel.pack(fill='x',pady=9)
        for i,title in enumerate(['Ответ ПК, мс','Максимум, мс','Сеанс','Измерение','Возраст, мс','Flash']):
            panel.columnconfigure(i,weight=1,uniform='card')
            f=tk.Frame(panel,bg='white',padx=10,pady=7)
            f.grid(row=0,column=i,sticky='ew',padx=(0,5))
            caption=tk.Label(f,text=title,bg='white',fg='#486272',font=('Segoe UI',10))
            caption.pack(anchor='w')
            if i==5:self.flash_title=caption
            v=tk.Label(f,text='—',bg='white',fg='#006c72',font=('Segoe UI Semibold',16))
            v.pack(anchor='w')
            self.cards.append(v)
        def line(s):
            lab=ttk.Label(box,text=s,anchor='w')
            lab.pack(fill='x',pady=2)
            return lab
        self.battery=line('LTC2942   •   Параметры батареи появятся во время опроса.')
        self.battery.configure(font=('Segoe UI Semibold',10),foreground='#006c72',wraplength=990)
        self.info=line('Подключите ГКИ. Первый корректный запрос запустит запись в память.')
        self.stats=line('Для чтения подключи внешнее питание и нажми «Остановить прибор».')
        self.values=line('Параметры появятся после прогрева датчиков.')
        table=ttk.Frame(box)
        table.pack(fill='both',expand=True,pady=8)
        cols=['Время ЗТС','Кадр','СП, мс','Ответ, мс','Сеанс','Замер','Возраст','Статус','Результат и события']
        self.grid=ttk.Treeview(table,columns=cols,show='headings',height=9)
        for col,w in zip(cols,[95,58,85,88,68,78,77,72,310]):
            self.grid.heading(col,text=col)
            self.grid.column(col,width=w,anchor='w' if col==cols[-1] else 'center',stretch=col==cols[-1])
        scroll=ttk.Scrollbar(table,command=self.grid.yview)
        self.grid.configure(yscrollcommand=scroll.set)
        scroll.pack(side='right',fill='y')
        self.grid.pack(fill='both',expand=True)
        self.grid.tag_configure('bad',foreground='#a52d21',background='#fff1eb')
        self.grid.tag_configure('even',background='#f3f8fa')
        self.status=line('Готово' if self.port.get() else 'COM-порты не найдены. Подключите адаптер и обновите список.')
        self.path=line('Журналы сохраняются в папке logs рядом с программой.')
        line('Ответ ПК ≈ время до последнего байта минус 1,36 мс. Задержки USB входят в оценку. Остановка опроса не выключает запись ГКИ.')
        self.events=queue.Queue()
        self.cancel=threading.Event()
        self.shutdown=threading.Event()
        self.port.trace_add('write',lambda *_: self.flash_title.configure(text='Flash'))
        self.port.trace_add('write',lambda *_: self.battery.configure(text='LTC2942   •   Ожидание опроса'))
        self.paused=threading.Event()
        self.current_mode=MODES[self.mode.get()]
        self.mode.trace_add('write',lambda *_:setattr(self,'current_mode',MODES[self.mode.get()]))
        self.busy(False)
        self.closing=False
        root.protocol('WM_DELETE_WINDOW',self.close)
        self.timer=root.after(50,self.update)
        root.bind('<Destroy>',self.destroyed,add='+')

    def destroyed(self,event):
        if event.widget is self.root:
            self.cancel.set()
            self.root.after_cancel(self.timer)

    def settings(self):
        fmt=int(self.fmt.get())
        carrier=proto.CARRIERS.index(self.car.get())
        ncod=proto.CODEBOOKS.index(self.code.get())
        return fmt,carrier,ncod,proto.frame_timing(fmt,carrier,ncod)

    def show_timing(self,*_):
        fmt,carrier,_,t=self.settings()
        pause=f'{t.slots} × {t.per_slot}' if t.slots else 'нет'
        text=(f'Кадр {t.period_us/1e6:.6f} с    •    СП 4 вектора    •    Данные {t.data}    •    Паузы {pause}'
              f'    •    Вектор {32*proto.HALF_US[carrier]/1000:.3f} мс').replace('.',',')
        if fmt in (30,31): text+='    •    Геомаш — опрос ГКИ только на стенде'
        self.timing['text']=text

    def ports(self):
        names=sorted(p.device for p in serial.tools.list_ports.comports())
        self.inputs[0]['values']=names
        if self.port.get() not in names: self.port.set(names[0] if names else '')
        if hasattr(self,'status'): self.status['text']='Порты обновлены' if names else 'COM-порты не найдены'

    def busy(self,running,polling=False):
        self.running=running
        for w in self.inputs:
            w.configure(state='disabled' if running else 'readonly' if isinstance(w,ttk.Combobox) else 'normal')
        for w in [self.refresh,self.run,self.flash,self.dump,self.save,self.query,self.erase]: w.configure(state='disabled' if running else 'normal')
        self.pause.configure(state='normal' if polling else 'disabled',text='Пауза опроса')
        self.poll_active=polling
        self.device.configure(state='normal' if polling or not running else 'disabled')
        self.stop.configure(state='normal' if running else 'disabled',
                            text='Завершить опрос' if polling or not running else 'Отменить')

    def toggle(self):
        if self.paused.is_set():
            self.paused.clear()
            self.pause['text']='Пауза опроса'
        else:
            self.paused.set()
            self.pause['text']='Продолжить'
            self.status['text']='Опрос приостановлен. Отсчёт времени ЗТС продолжается.'

    def close(self):
        self.closing=True
        self.cancel.set()
        if not self.running: self.root.destroy()

    def send(self,*event): self.events.put(event)

    def launch(self,task,*args):
        self.cancel.clear()
        self.shutdown.clear()
        self.paused.clear()
        self.busy(True,task==self.polling)
        self.status['text']='Выполняется…'
        def worker():
            try:
                task(*args)
            except InterruptedError: self.send('status','Операция отменена.')
            except Exception as e: self.send('error',str(e))
            finally: self.send('done')
        threading.Thread(target=worker,daemon=True).start()

    def cancel_task(self):
        self.cancel.set()
        for w in [self.stop,self.device,self.pause]: w.configure(state='disabled')

    def query_state(self):
        name=self.port.get()
        if not name: return messagebox.showwarning('Порт','Выбери COM-порт.')
        self.launch(self.state_worker,name)

    def wire_trace(self,port):
        name=getattr(port,'port',None) or 'COM'
        parts=[]
        def trace(direction,data):
            raw=data.hex(' ').upper() or 'нет ответа'
            text=f'{direction} {raw}'
            if data in (proto.ERASE_PACKET,proto.FLASH_DIAG,proto.FLASH_LAYOUT): parts.clear()
            if data==proto.STATE_PACKET and len(parts)>1:
                parts[:]=[parts[0]]
            parts.append(text)
            self.send('wire','   |   '.join(parts))
            try:
                folder=BASE/'logs'
                folder.mkdir(exist_ok=True)
                with (folder/'control.log').open('a',encoding='utf8') as f:
                    f.write(f'{datetime.datetime.now().isoformat(timespec="milliseconds")} {name} {text}\n')
            except OSError as err:
                self.send('path',f'Не удалось сохранить control.log — {err}')
        return trace

    def state_worker(self,name):
        with serial.Serial(name,proto.BAUD,timeout=.2,write_timeout=.3) as port:
            trace=self.wire_trace(port)
            state,frame=proto.read_state(port,trace)
            diag=proto.flash_diag(port,trace) if state in (4,5) else ''
        label={0:'установка времени',1:'очистка памяти',2:'ожидание',3:'работает',4:'выключен',5:'ошибка стирания Flash'}.get(state&0x7f,'неизвестно')
        if state&0x80: label+=', питание датчиков включено'
        self.send('clock',f'Кадр ГКИ {frame}')
        self.send('info',f'Состояние прибора — {label} (0x{state:02X})   •   Кадр ГКИ {frame}')
        self.send('status','0x37 • CRC верна. '+(diag or 'Состояние и номер кадра прочитаны.'))

    def request_stop(self):
        name=self.port.get()
        if not name: return messagebox.showwarning('Порт','Выбери COM-порт.')
        if self.poll_active:
            self.shutdown.set()
            self.cancel.set()
        else:
            self.launch(self.stop_idle,name)
        for w in [self.stop,self.device,self.pause]: w.configure(state='disabled')
        self.status['text']='Остановка прибора и проверка состояния по 0x37…'

    def stop_idle(self,name):
        with serial.Serial(name,proto.BAUD,timeout=.075,write_timeout=.3) as port:
            self.finish_device(port)

    def finish_device(self,port):
        frame=proto.stop_device(port,self.wire_trace(port))
        self.send('clock',f'ГКИ выключен   •   Кадр ГКИ {frame}')
        self.send('info',f'Состояние прибора — выключен (0x04)   •   Кадр ГКИ {frame}   •   Новый опрос запустит запись.')
        self.send('status','Остановка подтверждена по 0x37. Нажми «Считать память» или «Сверить Flash по COM…».')

    def request_erase(self):
        name=self.port.get()
        if not name: return messagebox.showwarning('Порт','Выбери COM-порт.')
        if not messagebox.askyesno('Стереть память ГКИ?',
                f'На {name} будут удалены все сеансы ГКИ. Восстановить их нельзя.\n\n'
                'Убедись, что архив сохранён и внешнее питание подключено. Стереть память?',
                icon='warning',default='no'):
            return
        self.launch(self.erase_worker,name)
        self.stop.configure(text='Прекратить контроль')

    def erase_worker(self,name):
        with serial.Serial(name,proto.BAUD,timeout=.25,write_timeout=.3) as port:
            proto.erase_flash(port,self.cancel,lambda s:self.send('status',s),self.wire_trace(port))
        self.send('erased')

    def download(self):
        if not self.port.get(): return messagebox.showwarning('Порт','Выбери COM-порт.')
        self.launch(self.download_worker,self.port.get())

    def download_worker(self,name):
        folder=BASE/'logs'
        folder.mkdir(exist_ok=True)
        path=folder/datetime.datetime.now().strftime('flash_%Y%m%d_%H%M%S_%f.raw')
        with serial.Serial(name,proto.BAUD,write_timeout=.3) as port:
            pages=proto.save_flash(port,path,self.cancel,lambda text:self.send('status',text))
        self.send('path',str(path))
        self.send('status',f'Сохранено {pages} стр.   •   Декодирование архива…')
        csv_path=path.with_suffix('.csv')
        diagnostics=path.with_suffix('.errors.txt')
        with path.open('rb') as raw, csv_path.open('x',encoding='utf-8-sig',newline='') as out, diagnostics.open('x',encoding='utf8') as log:
            errors=proto.export(raw,csv.writer(out),log)
        if not errors: diagnostics.unlink()
        self.send('status',f'Сохранены RAW и CSV   •   {pages} стр.   •   '+
                  ('Есть повреждения, см. .errors.txt' if errors else 'CRC проверены'))

    def battery_read(self,port):
        try:
            d=proto.read_battery(port)
            capacity=(f"{d['left']:.3f} А·ч ({d['pct']}%)   •   {d['hours']} ч"
                      if d['left'] or d['pct'] else '0% или ёмкость не задана')
            text=(f"{d['volts']:.3f} В   •   {d['current']:.2f} мА   •   {d['temp']:.1f} °C"
                  f"   •   Расход {d['used']:.3f} А·ч   •   Остаток {capacity}   •   Статус 0x{d['status']:02X}")
        except (ValueError, OSError) as e:
            text=str(e)
        self.send('battery',time.strftime('LTC2942   •   %H:%M:%S   •   ')+text)

    def start(self):
        try:
            if not self.port.get(): raise ValueError('Выберите порт')
            fmt,carrier,ncod,timing=self.settings()
            interval=float(self.interval.get().replace(',','.'))
            limit=float(self.limit.get().replace(',','.'))
            if not (100<=interval<=60000 and 1<=limit<=50):
                raise ValueError('Опрос 100…60000 мс, порог 1…50 мс.')
        except (ValueError,OverflowError) as e: return messagebox.showerror('Настройки',str(e))
        self.grid.delete(*self.grid.get_children())
        for card in self.cards: card['text']='—'
        self.wire['text']='После остановки прибора здесь появятся пакеты 0xF5 и 0x37'
        self.values['text']='Ожидание измерения'
        self.battery['text']='LTC2942   •   Ожидание данных'
        self.info['text']=self.stats['text']=''
        self.clock['text']='Ожидание СП'
        self.launch(self.polling,self.port.get(),fmt,carrier,ncod,timing,interval,limit)

    def polling(self,name,fmt,carrier,ncod,timing,interval,limit):
        period=timing.period_us
        folder=BASE/'logs'
        folder.mkdir(exist_ok=True)
        path=folder/datetime.datetime.now().strftime('poll_%Y%m%d_%H%M%S_%f.csv')
        tracker=proto.Tracker()
        timeline=proto.Timeline()
        count=lost=late=0
        peak=0
        with serial.Serial(name,proto.BAUD,timeout=.075,write_timeout=.2) as port, path.open('x',newline='',encoding='utf-8-sig') as f:
            log=csv.DictWriter(f,fieldnames=proto.FIELDS)
            log.writeheader()
            self.send('path',str(path))
            try:
                info=proto.probe_flash(port,legacy=False)
                title=(f'Flash • {info.pages//4096} МиБ' if info and info.pages else 'Flash')
            except ValueError:
                title='Flash • ошибка CRC'
            self.send('flash_title',title)
            origin=due=check_battery=time.perf_counter_ns()
            while not self.cancel.is_set():
                if self.paused.is_set():
                    self.cancel.wait(.05)
                    due=time.perf_counter_ns()
                    continue
                if time.perf_counter_ns()<due:
                    self.cancel.wait(min(.04,max(0,(due-time.perf_counter_ns())/1e9)))
                    continue
                d=proto.poll(port,origin,fmt,carrier,period,self.current_mode,limit,timeline)
                d.update(ncod=ncod,frame_us=period,pause_vectors=timing.slots*timing.per_slot)
                count+=1
                bad=tracker.bad
                if d['result']=='OK':
                    d['events']=tracker.check(d)
                elif d['result']=='поздно': late+=1
                else: lost+=1
                if 'status' in d: peak=max(peak,d['reply_ms'])
                log.writerow(d)
                f.flush()
                stats=(f'Запросов {count}    •    Поздних {late}    •    Ошибок связи {lost}    •    Замечаний {tracker.bad}'
                       f'    •    Повторов {tracker.repeats}    •    Не опрошено замеров {tracker.skips}    •    Смен сеанса {tracker.changes}')
                self.send('row',d,peak,stats,bad!=tracker.bad)
                due+=round(interval*1e6)
                now=time.perf_counter_ns()
                if ('status' in d and now>=check_battery and due-now>85000000
                    and not self.cancel.is_set() and not self.paused.is_set()):
                    self.battery_read(port)
                    check_battery=now+2000000000
                if due<time.perf_counter_ns(): due=time.perf_counter_ns()+round(interval*1e6)
            if self.shutdown.is_set():
                self.finish_device(port)
                return
        self.send('status','Опрос завершён. Запись продолжается. Для чтения нажми «Остановить прибор».')

    def archive(self,online):
        if online and not self.port.get(): return messagebox.showwarning('Порт','Выберите COM-порт.')
        path=filedialog.askopenfilename(title='Журнал опроса этого ГКИ',initialdir=BASE/'logs',filetypes=[('Журнал','*.csv')])
        if not path: return
        dump=None
        if not online:
            dump=filedialog.askopenfilename(title='Физический дамп от нулевой страницы')
            if not dump: return
        self.launch(self.compare,Path(path),self.port.get(),dump)

    def compare(self,path,name,dump):
        refs=proto.references(path)
        report=path.with_name(path.stem+datetime.datetime.now().strftime('_flash_%H%M%S_%f.csv'))
        with report.open('x',newline='',encoding='utf-8-sig') as out:
            writer=csv.writer(out)
            if dump:
                with open(dump,'rb') as raw:
                    if raw.seek(0,2)%256: raise ValueError('Нужны полные страницы по 256 байт')
                    def pages():
                        for p in reversed(range(Path(dump).stat().st_size//256)):
                            if self.cancel.is_set(): raise InterruptedError
                            raw.seek(p*256)
                            b=raw.read(256)
                            if b!=b'\xff'*256: yield p,b
                    result=proto.verify(pages(),refs,writer)
            else:
                with serial.Serial(name,proto.BAUD,write_timeout=.3) as port:
                    blocks=proto.read_tail(port,min(refs[2]),self.cancel,lambda s:self.send('status',s))
                    result=proto.verify(blocks,refs,writer)
        self.send('path',str(report))
        self.send('report',result)

    def row(self,d,peak,stats,bad):
        accepted=d['result']=='OK'
        b=d.get('status',0)
        val=d['reply_ms']
        details=d['result']+'  '+d.get('events','')
        self.clock['text']=f"Кадр {d['frame']}   •   СП {d['sp_ms']} мс"
        self.stats['text']=stats
        self.status['text']=details if not self.paused.is_set() else 'Пауза'
        for w,v in zip(self.cards,[val or '—',peak or '—',d.get('session','—'),d.get('sample','—'),
                      '—' if d.get('age_ms') in (None,65535) else d['age_ms'],
                      '—' if d.get('flash_pct') in (None,255) else str(d['flash_pct'])+' %']):
            w['text']=v
        self.cards[5]['fg']='#006c72' if accepted and b&8 else '#ac331d'
        self.cards[0]['fg']='#006c72' if accepted else '#ac331d'
        self.info['text']=('' if accepted else 'Не принят   •   ')+ '  /  '.join(k for i,k in enumerate(proto.STATUS) if b>>i&1)
        self.values['text']=('    '.join(f"{k} {d[k]:.2f}" for k in ['ZU','AZ','OTK','MOTK','GK','Gmod','Hmod','T'])
                             if accepted and b&1 else 'Нет принятого действительного замера')
        tag='bad' if bad or not accepted else 'even' if len(self.grid.get_children())%2==0 else ''
        self.grid.insert('',0,values=[d['request_ms'],d['frame'],d['sp_ms'],val,d.get('session',''),d.get('sample',''),d.get('age_ms',''),f'{b:02X}' if 'status' in d else '',details],tags=(tag,))
        if len(self.grid.get_children())>500: self.grid.delete(self.grid.get_children()[-1])

    def update(self):
        while not self.events.empty():
            kind,*args=self.events.get()
            if kind=='done':
                self.busy(False)
                if self.closing: return self.root.destroy()
            elif kind=='erased':
                for i in (2,3,4): self.cards[i]['text']='—'
                self.cards[5]['text']='0%'
                self.info['text']='Память стёрта и проверена. Прибор выключен (0x04).'
                self.status['text']='Готово   •   0x37 → 0x01 → 0x04   •   Следующий опрос начнёт сеанс 1.'
            elif kind=='row': self.row(*args)
            elif kind=='error':
                self.status['text']='Ошибка операции'
                if not self.closing: messagebox.showerror('ГКИ',args[0])
            elif kind=='report':
                r=args[0]
                text=('Найдено {found}   •   Нет в памяти {missing}   •   Ошибок {errors}   •   Нет заголовков {headers}'
                      '   •   Совпало опросов {matched}   •   СП {sp}').format(**r)
                self.status['text']=text
                messagebox.showinfo('Сверка Flash',text.replace('   •   ','\n')+('' if r['sp'] else '\nСинхронизация по СП не подтверждена.'))
            else: getattr(self,kind)['text']=args[0]
        self.timer=self.root.after(50,self.update)

if __name__=='__main__':
    root=tk.Tk()
    App(root)
    root.mainloop()

