Bool:=@{false:*;true:*;};helper:=\x:Bool=>x;f:=\x:Bool=>helper (x @false=>Bool.true @true=>Bool.false);G:=@f;w:=G.case0 Bool.true ((@helper).case0 Bool.true);w::G Bool.false Bool.true;
