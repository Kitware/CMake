The |VS_TOOLSET_DEFAULT| toolset that comes with |VS_VERSION| is selected
by default.  The :variable:`CMAKE_GENERATOR_TOOLSET` option may be set, perhaps
via the :option:`cmake -T` option, to specify another toolset.

By default this generator uses the 64-bit variant of the host tools on x64
hosts and the 32-bit variant otherwise.  See the
:variable:`CMAKE_VS_PLATFORM_TOOLSET_HOST_ARCHITECTURE` for more details.
