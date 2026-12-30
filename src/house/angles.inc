// Inverse trigonometry shared by both freestanding ARM9 programs.
float atan2f(float y,float x){
    float a=fabsf(x),b=fabsf(y);
    if(a+b==0)return 0;
    float z=a>b?b/a:a/b;
    bool reduce=z>.41421356f;
    if(reduce)z=(z-1)/(z+1);
    float q=z*z,t=z*(1-q*(1.f/3-q*(1.f/5-q*(1.f/7-q*(1.f/9-q/11)))));
    if(reduce)t+=.7853981634f;
    if(b>a)t=1.570796327f-t;
    if(x<0)t=3.141592654f-t;
    return y<0?-t:t;
}
float acosf(float x){return atan2f(sqrtf(1-x*x),x);}
float asinf(float x){return atan2f(x,sqrtf(1-x*x));}
