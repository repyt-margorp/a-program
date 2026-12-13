Bool:=@{false:*;true:*;};helper:=\x:Bool=>\y:Bool=>x;f:=\b:Bool=>&(helper b);G:=@f;w:=\b:Bool=>G.case0 b;w::(b:Bool)->G b &(helper b);
