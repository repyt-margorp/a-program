Bool:=@{false:*;true:*;};helper:=\x:Bool=>x;f:=\x:Bool=>{b:=x @false=>Bool.true @true=>Bool.false;helper b;};G:=@f;w:=G.case0 Bool.true ((@helper).case0 Bool.true);w::G Bool.false Bool.true;
