# The one look of blood, on the skin, in the air and on the ground (anatomy.py and blood_unify.py both read it).
# Fresh blood is a deep opaque red and wet; as it dries it goes dark brownish red and dull, fast at first and then slowly
# (oxyhaemoglobin turning to methaemoglobin and on to hemichrome). Linear colours.
import unreal

FRESH = unreal.LinearColor(0.11, 0.0035, 0.0028, 1.0)
DRIED = unreal.LinearColor(0.028, 0.006, 0.0045, 1.0)
FRESH_ROUGHNESS = 0.22
DRIED_ROUGHNESS = 0.6
SPECULAR = 0.3
# The finest mist is the only blood that lets light through: this opaque.
MIST_OPACITY = 0.55
# A drop in flight: the same fresh blood, a little lighter and sharper in its sheen than blood lying on skin, because a
# drop a few millimetres across is seen by the light through it and the glint on it; so it reads against sky and grass.
DROP = unreal.LinearColor(0.17, 0.006, 0.0045, 1.0)
DROP_ROUGHNESS = 0.12
DROP_SPECULAR = 0.5
