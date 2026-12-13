Bool:=@{false:*;true:*;};Box:=@{box:Bool->*;};make:=\b:Bool=>Box.box b;f:=\b:Bool=>(make b) @box x=>x;G:=@f;w:=\b:Bool=>G.case0 b b ((@make).case0 b);w::(b:Bool)->G b b;
