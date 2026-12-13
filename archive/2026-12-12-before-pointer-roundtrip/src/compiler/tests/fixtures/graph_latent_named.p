Bool:=@{false:*;true:*;};helper:=\x:Bool=>x @false=>Bool.true @true=>Bool.false;f:=\b:Bool=>&(\x:Bool=>helper b);G:=@f;w:=\b:Bool=>G.case0 b;w::(b:Bool)->G b &(\x:Bool=>helper b);
