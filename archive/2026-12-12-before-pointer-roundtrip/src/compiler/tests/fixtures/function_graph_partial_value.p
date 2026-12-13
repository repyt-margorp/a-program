Bool:=@{false:*;true:*;};choose:=\x:Bool=>\y:Bool=>x;p:=choose Bool.true;G:=@p;w:=\y:Bool=>G.case0 y;w::(y:Bool)->G y Bool.true;
