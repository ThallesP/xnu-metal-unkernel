(module
 (type $ft (func))
 (type $ct (cont $ft))
 (elem declare func $f)
 (func $f (type $ft))
 (func (export "mk") (result (ref null $ct)) (cont.new $ct (ref.func $f))))
