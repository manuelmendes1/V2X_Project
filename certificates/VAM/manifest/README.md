# VAM manifest

`vam-profile.sha256` pins the public normative inputs and the profile
decisions used by the validated VAM generation. It contains hashes only.

No private keys, root keys, tickets or certificates are stored here. The
runtime issuer writes its outputs to a temporary directory outside the
repository; evidence keeps the path, profile, ticket count and public
manifest hash.

The hash lines use the path of the archived normative inputs in
`docs/etapa11-vam/wcomp-recovery-20261211/normative/` when present in this
repository, and the provenance directory from the validation run otherwise.
