#include "State.h"

#include "Paths.h"
#include "Products.h"

namespace DillonBastanUpdater
{
namespace
{
const juce::Array<juce::var>* getArray(const juce::DynamicObject& object,
	                                   const juce::Identifier& name)
{
	return object.getProperty(name).getArray();
}
}

bool StateStore::load()
{
	m_jobs.clear();
	m_hosts.clear();
	m_products.clear();
	const auto file = serviceStateFile();
	if (!file.existsAsFile()) return true;
	if (file.getSize() > 1024 * 1024) return false;
	const auto root = juce::JSON::parse(file.loadFileAsString());
	const auto* object = root.getDynamicObject();
	if (object == nullptr || (int)object->getProperty("schema") != 1) return false;
	const auto* jobs = getArray(*object, "jobs");
	const auto* hosts = getArray(*object, "hosts");
	const auto* products = getArray(*object, "products");
	if (jobs == nullptr || hosts == nullptr || products == nullptr) return false;

	for (const auto& value : *jobs)
	{
		const auto* entry = value.getDynamicObject();
		if (entry == nullptr) return false;
		JobStateData job;
		job.product = entry->getProperty("product").toString();
		job.version = entry->getProperty("version").toString();
		job.installer = entry->getProperty("installer").toString();
		job.sha256 = entry->getProperty("sha256").toString();
		job.envelope = entry->getProperty("envelope").toString();
		job.message = entry->getProperty("message").toString();
		job.state = (int)entry->getProperty("state");
		job.updated = (juce::int64)entry->getProperty("updated");
		if (findProduct(job.product) == nullptr || job.version.length() > 64 ||
		    job.installer.length() > 4096 || job.sha256.length() != 64 ||
		    job.envelope.getNumBytesAsUTF8() > 256 * 1024 || job.message.length() > 512 ||
		    job.state < 0 || job.state > 6)
			return false;
		m_jobs.push_back(std::move(job));
	}

	for (const auto& value : *hosts)
	{
		const auto* entry = value.getDynamicObject();
		if (entry == nullptr) return false;
		HostStateData host;
		host.product = entry->getProperty("product").toString();
		host.process = (uint64_t)(juce::int64)entry->getProperty("process");
		host.token = (uint64_t)(juce::int64)entry->getProperty("token");
		if (findProduct(host.product) == nullptr || host.process == 0 || host.token == 0)
			return false;
		m_hosts.push_back(std::move(host));
	}

	for (const auto& value : *products)
	{
		const auto* entry = value.getDynamicObject();
		if (entry == nullptr) return false;
		ProductStateData product;
		product.product = entry->getProperty("product").toString();
		product.installedVersion = entry->getProperty("installedVersion").toString();
		if (findProduct(product.product) == nullptr || product.installedVersion.length() > 64)
			return false;
		m_products.push_back(std::move(product));
	}
	return true;
}

bool StateStore::save() const
{
	juce::Array<juce::var> jobs;
	for (const auto& job : m_jobs)
	{
		juce::DynamicObject::Ptr object(new juce::DynamicObject());
		object->setProperty("product", job.product);
		object->setProperty("version", job.version);
		object->setProperty("installer", job.installer);
		object->setProperty("sha256", job.sha256);
		object->setProperty("envelope", job.envelope);
		object->setProperty("message", job.message);
		object->setProperty("state", job.state);
		object->setProperty("updated", job.updated);
		jobs.add(juce::var(object.get()));
	}
	juce::Array<juce::var> hosts;
	for (const auto& host : m_hosts)
	{
		juce::DynamicObject::Ptr object(new juce::DynamicObject());
		object->setProperty("product", host.product);
		object->setProperty("process", (juce::int64)host.process);
		object->setProperty("token", (juce::int64)host.token);
		hosts.add(juce::var(object.get()));
	}
	juce::Array<juce::var> products;
	for (const auto& product : m_products)
	{
		juce::DynamicObject::Ptr object(new juce::DynamicObject());
		object->setProperty("product", product.product);
		object->setProperty("installedVersion", product.installedVersion);
		products.add(juce::var(object.get()));
	}
	juce::DynamicObject::Ptr root(new juce::DynamicObject());
	root->setProperty("schema", 1);
	root->setProperty("jobs", juce::var(jobs));
	root->setProperty("hosts", juce::var(hosts));
	root->setProperty("products", juce::var(products));
	const auto file = serviceStateFile();
	if (file.getParentDirectory().createDirectory().failed()) return false;
	juce::TemporaryFile temporary(file);
	return temporary.getFile().replaceWithText(juce::JSON::toString(juce::var(root.get()), true)) &&
	       temporary.overwriteTargetFileWithTemporary();
}

JobStateData* StateStore::find(const juce::String& product)
{
	for (auto& job : m_jobs)
		if (job.product == product) return &job;
	return nullptr;
}

const JobStateData* StateStore::find(const juce::String& product) const
{
	for (const auto& job : m_jobs)
		if (job.product == product) return &job;
	return nullptr;
}

JobStateData& StateStore::put(JobStateData job)
{
	if (auto* existing = find(job.product))
	{
		*existing = std::move(job);
		return *existing;
	}
	m_jobs.push_back(std::move(job));
	return m_jobs.back();
}

bool StateStore::addHost(HostStateData host)
{
	for (const auto& entry : m_hosts)
		if (entry.product == host.product && entry.process == host.process &&
		    entry.token == host.token)
			return false;
	m_hosts.push_back(std::move(host));
	return true;
}

void StateStore::removeHost(uint64_t process, uint64_t token)
{
	m_hosts.erase(std::remove_if(m_hosts.begin(), m_hosts.end(),
	                            [=](const auto& host)
	                            { return host.process == process && host.token == token; }),
	              m_hosts.end());
}

void StateStore::setInstalledVersion(const juce::String& product, const juce::String& version)
{
	for (auto& entry : m_products)
		if (entry.product == product)
		{
			entry.installedVersion = version;
			return;
		}
	m_products.push_back({product, version});
}

juce::String StateStore::installedVersion(const juce::String& product) const
{
	for (const auto& entry : m_products)
		if (entry.product == product) return entry.installedVersion;
	return {};
}
}  // namespace DillonBastanUpdater
