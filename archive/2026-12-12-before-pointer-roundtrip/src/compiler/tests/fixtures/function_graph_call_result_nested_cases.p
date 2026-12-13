Bool:=@{false:*;true:*;};
helper:=\x:Bool=>x;
f:=\x:Bool=>{b:=helper x;b @(s=>Bool) @false=>{c:=helper Bool.true;c @(s=>Bool) @false=>Bool.false @true=>Bool.true;} @true=>Bool.false;};
G:=@f;
w:=G.case1 Bool.false ((@helper).case0 Bool.false) ((@helper).case0 Bool.true);
w::G Bool.false Bool.true;
