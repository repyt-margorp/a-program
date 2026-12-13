Bool:=@{false:*;true:*;};helper:=\A:@=>\x:A=>x;partial:=helper Bool;f:=\x:Bool=>partial x;G:=@f;w:=\x:Bool=>G.case0 x x ((@partial).case0 x);w::(x:Bool)->G x (#EXTRACT(f x));
