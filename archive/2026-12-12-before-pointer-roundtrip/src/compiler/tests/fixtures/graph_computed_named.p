Bool:=@{false:*;true:*;};helper:=\b:Bool=>b;f:=\b:Bool=>(helper b) @false=>Bool.true @true=>Bool.false;G:=@f;w:=G.case0 Bool.false ((@helper).case0 Bool.false);w::G Bool.false Bool.true;
