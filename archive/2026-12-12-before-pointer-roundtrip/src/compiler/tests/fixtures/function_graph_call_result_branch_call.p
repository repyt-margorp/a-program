Bool:=@{false:*;true:*;};
helper:=\x:Bool=>x;
f:=\x:Bool=>{b:=helper x;b @(s=>Bool) @false=>helper Bool.true @true=>helper Bool.false;};
G:=@f;
w:=\x:Bool=>x @(s=>G s (#EXTRACT(f s))) @false=>G.case0 Bool.false ((@helper).case0 Bool.false) Bool.true ((@helper).case0 Bool.true) @true=>G.case1 Bool.true ((@helper).case0 Bool.true) Bool.false ((@helper).case0 Bool.false);
w::(x:Bool)->G x (#EXTRACT(f x));
