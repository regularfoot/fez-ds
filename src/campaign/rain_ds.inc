    // The logical pools, independent random stream, thunder and lightning
    // run on every physics tick. Project a sparse set of the brightest
    // streaks and roof splashes at display time on the small LCD.
    void rainfall(const Game& g){
        if(!g.room().rainy()||sceneScale!=1024)return;
        auto& w=g.rain;
        Pixel blue=rgb8(0x91b6ff);
        for(unsigned j=0;j<w.count;++j){
            auto& p=w.drops[j];
            if(p.alpha<48)continue;
            int u=x(p.pos);
            if(unsigned(u)>=256)continue;
            int center=y(p.pos)+px(p.age*50);
            int half=px(.5f*p.length),lo=center-half,hi=center+half;
            if(lo>=192||hi<=0)continue;
            int d=z(p.pos);
            int opacity=projection::nearest(p.alpha*.125f*bounded((.6f-p.age)/.06f));
            int step=(opacity<<10)/(2*half);
            if(lo<0)lo=0;
            if(hi>192)hi=192;
            int a=step*(lo-center+half);
            for(int i=lo;i<hi;++i,a+=step){
                int k=i*256+u;
                if(d>=depth[k])pixels[k]=blend(pixels[k],blue,a>>10);
            }
        }
        for(unsigned j=0;j<w.splashes;++j){
            auto& p=w.spray[j];
            if(p.alpha<116)continue;
            float t=p.age;
            Vec3 q{p.pos.x+t*p.velocity.x,p.pos.y+t*(p.velocity.y-.2f*(1+t/Tick)),
                   p.pos.z+t*p.velocity.z};
            int u=x(q),v=y(q);
            if(unsigned(u)>=256||unsigned(v)>=192)continue;
            int k=v*256+u;
            if(z(q)>=depth[k])pixels[k]=blend(pixels[k],blue,
                projection::nearest(p.alpha*.125f*bounded((.275f-t)/.1375f)));
        }
    }

