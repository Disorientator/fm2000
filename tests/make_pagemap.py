"""Builds release/page-map.png (the hi-res page map) from the sprite sheet that tests/page_shots.c writes.
Usage: python3 tests/make_pagemap.py pagemap.ppm release/page-map.png   (needs Pillow and the Inter font)"""
import sys
from PIL import Image, ImageDraw, ImageFont
SPRITE=Image.open(sys.argv[1]).convert("RGB")
def page_shot(i): return SPRITE.crop(((i%6)*240,(i//6)*240,(i%6)*240+240,(i//6)*240+240))
F="/usr/share/fonts/opentype/inter/"
K=2
def f(n,s): return ImageFont.truetype(F+n,s*K)
B=f("Inter-Bold.otf",22); R=f("Inter-Regular.otf",14); T=f("Inter-Bold.otf",40); S=f("Inter-Regular.otf",18); H=f("Inter-Bold.otf",17); TG=f("Inter-Bold.otf",11)
BG=(17,19,21); PANEL=(30,34,38); LINE=(58,64,70); TXT=(232,236,238); DIM=(140,148,154); CY=(0,230,235); AMB=(255,165,0); GRN=(90,220,120)
G,S_,B_="GRAPH","SCREEN","BARS"
cols=[
("HOME","click","click again, or turn ALGORITHM: next view",False,[("HOME  SCOPE","Time · Gain · Trig · Hold",G),("HOME  SPECTRUM","Range · Slope · Fall · Peak",G)]),
("EDIT","click","click again: next row",False,[
 ("OSC 1","Wave · Ctrl 1 · Ctrl 2 · DWGS",G),("OSC 2","Wave · Mod · Semitone · Tune",G),("MIXER / PORTA","Osc 1 · Osc 2 · Noise · Porta",G),
 ("FILTER","Cutoff · Res · EG Int · Type",G),("KEY / VELOCITY","Filt Key · Filt Vel · Amp Key · Amp Vel",B_),("AMP","Level · Pan · Gate · Distort",G)]),
("ENV","click","",False,[("FILTER EG","Attack · Decay · Sustain · Release",G),("AMP EG","Attack · Decay · Sustain · Release",G)]),
("LFO","click","",False,[("LFO 1","Wave · Key Sync · BPM · Freq",G),("LFO 2","Wave · Key Sync · BPM · Freq",G)]),
("FX","click","",False,[("DELAY","Type · Sync · Time · Depth",G),("MOD FX","Type · Speed · Depth",G),("EQ","Hi Freq · Hi Gain · Lo Freq · Lo Gain",G)]),
("SEL","click","hold: switch T1 / T2",False,[("PROGRAM MODE","Mode · Voices · Split At",B_),("VOICE 1 / 2","Assign · Trigger · Priority · Unison Detune",B_),("VOICE 2 / 2","Tune · Bend · Transpose · Vibrato",B_)]),
("ARP","hold","click: arp on / off",True,[("ARP 1 / 2","Tempo · Type · Range · Gate",G),("ARP 2 / 2","Resolution · Swing · Latch · Target",B_)]),
("SEQ","hold","click: sequencer on / off",True,[("SEQ 1 / 2","Resolution · Last Step · Type · Key Sync",B_),("SEQ 2 / 2","Loop · Lane 1 · Lane 2 · Lane 3",B_),("SEQ STEPS","Step editor (keys pick the step)",S_)]),
("EDIT","hold","virtual patches",True,[("VIRTUAL PATCH 1","Source · Dest · Intensity",B_),("VIRTUAL PATCH 2","Source · Dest · Intensity",B_),("VIRTUAL PATCH 3","Source · Dest · Intensity",B_),("VIRTUAL PATCH 4","Source · Dest · Intensity",B_)]),
("GLO","click","",False,[("GLOBAL","MIDI channel · Tune · Transpose · Clock",B_),("SYSTEM","DSP load · Song mode · Auto-save · Version",B_)]),
("GLO","hold","patch overview",True,[("SIGNAL PATH 1 / 2","Audio path",S_),("SIGNAL PATH 2 / 2","Modulation",S_)]),
("SAVE","hold","click twice: save",True,[("PROGRAM NAME","Name editor",S_),("PROGRAM MANAGE","Store to · Delete · Init",B_)]),
("REC","click","hold: record mode",False,[("PATTERN","Note · Length · Steps · Tempo",S_),("SONG","Slot · Repeat · Length · Play",S_)]),
]

PG={'OSC 1': 0, 'OSC 2': 1, 'MIXER / PORTA': 2, 'FILTER': 3, 'KEY / VELOCITY': 4, 'AMP': 5, 'FILTER EG': 6, 'AMP EG': 7, 'LFO 1': 8, 'LFO 2': 9, 'DELAY': 10, 'MOD FX': 11, 'EQ': 12, 'ARP 1 / 2': 13, 'ARP 2 / 2': 14, 'SEQ 1 / 2': 15, 'SEQ 2 / 2': 16, 'SEQ STEPS': 17, 'GLOBAL': 18, 'SYSTEM': 19, 'PROGRAM NAME': 20, 'PROGRAM MANAGE': 21, 'PROGRAM MODE': 22, 'VOICE 1 / 2': 23, 'VOICE 2 / 2': 24, 'VIRTUAL PATCH 1': 25, 'VIRTUAL PATCH 2': 26, 'VIRTUAL PATCH 3': 27, 'VIRTUAL PATCH 4': 28, 'PATTERN': 29, 'SONG': 30, 'SIGNAL PATH 1 / 2': 31, 'SIGNAL PATH 2 / 2': 32, 'HOME  SCOPE': 33, 'HOME  SPECTRUM': 34}
CW=252*K; GAP=10*K; X0=30*K; Y0=120*K; HH=96*K; CAP=30*K; SH=240*K; RH=CAP+SH+14*K; N=len(cols); rows=6
W=X0*2+N*CW+(N-1)*GAP; Hh=Y0+HH+rows*RH+150*K
im=Image.new("RGB",(W,Hh),BG); d=ImageDraw.Draw(im)
d.text((X0,26*K),"FM-2000 · page map",font=T,fill=TXT)
d.text((X0,76*K),"One column per button, one row per page. Press the button again (or turn ALGORITHM) to step down the column; a button returns to the row you were last on.",font=S,fill=DIM)
def chip(x,y,t,c):
    w=d.textlength(t,font=TG)+14*K; d.rounded_rectangle((x,y,x+w,y+17*K),radius=5*K,outline=c,width=K); d.text((x+7*K,y+2*K),t,font=TG,fill=c); return w
def wrap(x,y,text,sep,font,maxw,fill):
    words=text.split(sep); line=""
    for w_ in words:
        t=(line+sep+w_) if line else w_
        if d.textlength(t,font=font)>maxw and line: d.text((x,y),line,font=font,fill=fill); y+=17*K; line=w_
        else: line=t
    d.text((x,y),line,font=font,fill=fill)
for ci,(name,how,sub,hold,pages) in enumerate(cols):
    x=X0+ci*(CW+GAP); acc=AMB if hold else CY
    d.rounded_rectangle((x,Y0,x+CW,Y0+HH-8*K),radius=10*K,fill=PANEL,outline=acc,width=2*K)
    d.text((x+14*K,Y0+10*K),name,font=B,fill=acc)
    tw=d.textlength(name,font=B); chip(x+14*K+tw+10*K,Y0+14*K,"HOLD" if hold else "CLICK",acc)
    if sub: wrap(x+14*K,Y0+42*K,sub," ",R,CW-28*K,DIM)
    for ri in range(rows):
        y=Y0+HH+ri*RH
        if ri<len(pages):
            p=pages[ri]; shot=page_shot(PG[p[0]]).resize((SH,SH),Image.NEAREST)
            d.text((x+2*K,y+4*K),str(ri+1),font=H,fill=acc); d.text((x+24*K,y+4*K),p[0],font=H,fill=TXT)
            ox=x+(CW-SH)//2; oy=y+CAP
            d.rectangle((ox-2*K,oy-2*K,ox+SH+K,oy+SH+K),outline=LINE,width=K); im.paste(shot,(ox,oy))
        else: d.rounded_rectangle((x,y+CAP,x+CW,y+CAP+SH),radius=8*K,outline=(36,40,44),width=K)
ly=Y0+HH+rows*RH+14*K
d.text((X0,ly),"Amber columns open on a half-second hold, cyan ones on a click.  ALGORITHM steps through the pages of the column you are in (the pattern and song pages use it for other things).  The screens are taken from the firmware's own renderer (factory preset A01, arpeggiator on, three keys held).",font=R,fill=DIM)
d.text((X0,ly+26*K),"OCT- / OCT+ shift the octave, HOME opens the scope and spectrum (the unit starts there), the filter page is the first one EDIT opens, PLAY/STOP starts the pattern (hold: all notes off).",font=R,fill=DIM)
im.save(sys.argv[2]); print(im.size)
