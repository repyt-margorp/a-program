Bool:=@{false:*;true:*;};Box:=@{box:(Bool->Bool)->*;};f:=\x:Bool=>Box.box (\y:Bool=>x);G:=@f;w:=\x:Bool=>G.case0 x;w::(x:Bool)->G x (Box.box (\y:Bool=>x));
