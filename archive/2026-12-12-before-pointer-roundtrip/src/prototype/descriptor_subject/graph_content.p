list_type := \a_type:@=>@{ nil:*; cons:a_type->*->*; };
copy := \a_type:@=>\xs:list_type a_type=>xs
	@nil=>(list_type a_type).nil
	@cons head tail=>(list_type a_type).cons head *tail;
graph := @copy;
permutation := \a_type:@=>@\left:list_type a_type=>@\right:list_type a_type=>{
	nil:* (list_type a_type).nil (list_type a_type).nil;
	keep:(head:a_type)->(xs:list_type a_type)->(ys:list_type a_type)->* xs ys->
		* ((list_type a_type).cons head xs) ((list_type a_type).cons head ys);
	swap:(x:a_type)->(y:a_type)->(xs:list_type a_type)->
		* ((list_type a_type).cons x ((list_type a_type).cons y xs))
			((list_type a_type).cons y ((list_type a_type).cons x xs));
	compose:(xs:list_type a_type)->(ys:list_type a_type)->(zs:list_type a_type)->
		* xs ys->* ys zs->* xs zs;
};
use := \a_type:@=>\xs:list_type a_type=>\ys:list_type a_type=>\p:graph a_type xs ys=>p
	@(input output self=>permutation a_type input output)
	@case0=>(permutation a_type).nil
	@case1 head tail result prior=>(permutation a_type).keep head tail result *prior;
use :: (a_type:@)->(xs:list_type a_type)->(ys:list_type a_type)->graph a_type xs ys->
	permutation a_type xs ys;
