function [d,mu,ml] = consensus_firmware_step(sine_ref,Vc,iu,il,enable,quantized)
%#codegen
% Exact controller for N=5, 10 SMs; call once per 400 us with previous round.
% Vc: 10x1; upper then lower. iu,il: same sign convention as the firmware.
% Set quantized=true to model transmitted voltage/current and sine resolution.
assert(numel(Vc)==10);
if quantized
    Vc = round(min(max(Vc,0),160)*4095/160)*160/4095;
    iu = round(min(max(iu+10,0),20)*4095/20)*20/4095-10;
    il = round(min(max(il+10,0),20)*4095/20)*20/4095-10;
    sine_ref = round(min(max(sine_ref,-1),1)*32767)/32767;
end
mu=(1-sine_ref)/2; ml=(1+sine_ref)/2;
d=zeros(10,1);
for i=1:10
    base=5*floor((i-1)/5); j=i-1-base;
    prev=base+mod(j+4,5)+1; nxt=base+mod(j+1,5)+1;
    e=.5*(Vc(prev)+Vc(nxt))-Vc(i);
    if abs(e)<.1,e=0;end
    if i<=5,m=mu;I=iu;else,m=ml;I=il;end
    d(i)=min(max(m+double(enable)*.2*e*tanh(I),0),1);
end
end
