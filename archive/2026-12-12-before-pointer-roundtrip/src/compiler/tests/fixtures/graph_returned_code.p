Bool:=@{false:*;true:*;};make:=\x:Bool=>&(\y:Bool=>x);G:=@make;w:=\x:Bool=>G.case0 x;w::(x:Bool)->G x &(\y:Bool=>x);
