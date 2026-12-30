#pragma once
// The amplifier, mute, LED and shutdown request share this register.
// Save only the two light switches. Leave brightness and the current
// state of every unrelated bit alone on both physical lid edges.
typedef struct { unsigned prior,armed; } LidLights;
static unsigned lidControl(LidLights* lights,unsigned control,unsigned closed){
    const unsigned both=0x0c;
    if(control&0x40)return control;
    if(closed){
        if(!lights->armed)lights->prior=control&both;
        lights->armed=1;
        return control&~both;
    }
    if(!lights->armed)return control;
    lights->armed=0;
    return (control&~both)|lights->prior;
}

// Sleep temporarily owns the amp and the power LED as well. Leave
// mute alone. Do not write to the separate brightness register.
static unsigned lidStandby(unsigned control){
    return control&0x40 ? control : (control&~0x3du)|0x10u;
}

// Called on ARM7 once per video frame. Only the matching odd edge
// means ARM9 reached a safe wait. Never reuse an earlier handshake.
typedef struct { unsigned edge,quiet,attempted; } LidSleep;
static int lidReady(LidSleep* s,unsigned edge,unsigned parked,unsigned busy){
    if(edge!=s->edge){
        s->edge=edge;s->quiet=0;s->attempted=0;
    }
    if(!(edge&1)||parked!=edge||busy||s->attempted){
        s->quiet=0;
        return 0;
    }
    if(++s->quiet<3)return 0;
    s->attempted=1;
    return 1;
}
