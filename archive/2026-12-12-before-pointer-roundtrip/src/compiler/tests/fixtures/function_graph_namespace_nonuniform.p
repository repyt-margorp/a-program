Bool:=@{false:*;true:*;};f:=\x:Bool=>x @(s=>Bool) @false=>Bool.true @true=>Bool.false;G:=@f;w:=(G Bool.false).case1;w::G Bool.true Bool.false;
