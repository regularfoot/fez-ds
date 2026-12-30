// Reuse only a sweep that just produced precisely its inputs. Pickup,
// pressure switches, puzzle validation and pushes still run every tick.
struct RestingSockets {
    const Game* owner=nullptr;
    unsigned level=~0u,side=0,count=0;
    float lift=0,lo=0,hi=0;
    BodyPose prior[8];
    bool exact=false;
    bool same(const Room& r,const Mechanisms& a) const {
        float now=r.offsets[1];
        return level==r.info.location && side==r.side && count==r.bodyCount &&
               (lift==now||(now>lo&&now<hi)) &&
               !memcmp(prior,a.poses,count*sizeof(BodyPose));
    }
    void clearance(const Room& r,const Mechanisms& a){
        // The large suspended arch in ZU_ZUISH moves above the letters.
        // Invalidate before any of its slabs can enter a floor, ceiling
        // or exposure query of these resting blocks (including gravity).
        lo=hi=lift;
        if(level!=AreaZuZuish)return;
        float bottom=1e6f,top=-1e6f;
        for(unsigned j=0;j<count;j++){
            float y=a.poses[j].center(r.bodies[j]).y;
            bottom=fminf(bottom,y-.625f);
            top=fmaxf(top,y+.625f);
        }
        lo=-1e6f;hi=1e6f;
        for(const auto& p:r.supports())if(p.motion){
            if(p.bottom()>top)lo=fmaxf(lo,top-(p.base-p.height/16.f)+.001f);
            else if(p.y<bottom)hi=fminf(hi,bottom-p.base-.001f);
            else{lo=hi=lift;return;}
        }
    }
    bool sweep(Game& g,const Room& r,int support,float dt) {
        auto& a=g.machines;
        bool sockets=g.location==AreaZu4Side;
        if((!sockets&&!gridRoom(g.location)) || !r.bodyCount || r.bodyCount>8 ||
           r.info.motions>1 || r.shapeCount!=r.bodyCount || support>=0 ||
           a.hand.phase!=Handling::None || a.blockTime || dt!=Tick){
            exact=false;return true;
        }
        if(owner==&g&&exact&&same(r,a))return false;
        for(unsigned j=0;j<r.bodyCount;++j){
            const auto& m=a.poses[j];
            unsigned actor=r.bodies[j].actor;
            if((sockets?actor!=SuckBlock:(actor!=Box&&actor!=SinkBox)) ||
               m.dirty||m.disabled||m.hidden||m.stage||!m.grounded||
               m.floating||m.velocity.x||m.velocity.y||m.velocity.z){
                exact=false;return true;
            }
        }
        owner=&g;level=g.location;side=r.side;count=r.bodyCount;lift=r.offsets[1];
        clearance(r,a);
        memcpy(prior,a.poses,count*sizeof(BodyPose));
        exact=true;
        return true;
    }
};
static RestingSockets sockets;

