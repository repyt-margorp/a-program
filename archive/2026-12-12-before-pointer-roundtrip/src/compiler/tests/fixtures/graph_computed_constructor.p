Bool:=@{false:*;true:*;};f:=\b:Bool=>Bool.false @false=>b @true=>Bool.true;G:=@f;w:=\b:Bool=>G.case0 b;w::(b:Bool)->G b b;
